/*
 * vp98 - V8 behind a 9P2000 file server.
 *
 * Runs as an APEX program on 9front.  It publishes /srv/<name> (the usual
 * pipe + /srv idiom), serves one synthetic tree, and evaluates JavaScript
 * with the V8 this tree was built against.
 *
 * Tree:
 *
 *   /clone                 read: "<id>\n" for a new job
 *   /<id>/ctl              write: "run", "start", "reset", "remove",
 *                                "timeout <ms>", "ns", "workspace"
 *   /<id>/src              read/write: the script
 *   /<id>/out              read: print() output of the last run
 *   /<id>/err              read: exception or timeout text
 *   /<id>/val              read: completion value, ToString()
 *   /<id>/status           read: "idle" | "queued" | "running" |
 *                                "ok <ms>ms" | "error <ms>ms"
 *
 * A run compiles and executes <id>/src in a fresh context.  "run" is
 * synchronous for the writer: its Rwrite comes back when that script is
 * done, but the server keeps serving other requests while it runs.
 * "start" enqueues the job and returns at once; poll status.  Jobs run on
 * a pool of worker threads, one V8 isolate per worker, so several jobs
 * execute at the same time.  A watchdog thread terminates the isolate
 * after the job's timeout, so a runaway script cannot wedge the server.
 */
#include <v8.h>
#include <libplatform/libplatform.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <climits>
#include <cstring>
#include <deque>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <signal.h>
#include <string>
#include <thread>
#include <vector>

extern "C" void _exits(char*);

/*
 * OS boundary.  On 9front the libc is 6c-built and cannot be linked into
 * clang code, so the runtime calls the native Plan 9 syscall ABI directly.
 * On Harvey the libc/libap are clang-built, so use their __open/__read/...
 * entry points; only create/remove/errstr need explicit declarations.
 */
#ifdef PLAN9FRONT
extern "C" long plan9syscall6(long, ...);

enum {
	SysBind   = 2,
	SysClose  = 4,
	SysOpen   = 14,
	SysRead   = 15,
	SysWrite  = 20,
	SysPipe   = 21,
	SysCreate = 22,
	SysRemove = 25,
	SysRfork  = 19,
	SysMount  = 46,
	SysErrstr = 41,
};

static int
p9_open(const char *path, int mode)
{
	return (int)plan9syscall6(SysOpen, (long)path, mode, 0, 0, 0, 0);
}

static long
p9_read(int fd, void *b, long n)
{
	return plan9syscall6(SysRead, fd, (long)b, n, 0, 0, 0);
}

static long
p9_write(int fd, const void *b, long n)
{
	return plan9syscall6(SysWrite, fd, (long)b, n, 0, 0, 0);
}

static int
p9_close(int fd)
{
	return (int)plan9syscall6(SysClose, fd, 0, 0, 0, 0, 0);
}

static int
p9_pipe(int *fd)
{
	return (int)plan9syscall6(SysPipe, (long)fd, 0, 0, 0, 0, 0);
}

static int
p9_create(const char *path, int mode, unsigned long perm)
{
	return (int)plan9syscall6(SysCreate, (long)path, mode, perm,
	    0, 0, 0);
}

static int
p9_remove(const char *path)
{
	return (int)plan9syscall6(SysRemove, (long)path, 0, 0, 0, 0, 0);
}

static int
p9_mount(int fd, int afd, const char *old, int flag, const char *aname)
{
	return (int)plan9syscall6(SysMount, fd, afd, (long)old, flag,
	    (long)aname, 0);
}
#else
extern "C" int __remove(const char*);
extern "C" int errstr(char*, unsigned int);

static int
p9_open(const char *path, int mode)
{
	return __open(path, mode);
}

static long
p9_read(int fd, void *b, long n)
{
	return (long)__read(fd, b, (size_t)n);
}

static long
p9_write(int fd, const void *b, long n)
{
	return (long)__write(fd, b, (size_t)n);
}

static int
p9_close(int fd)
{
	return __close(fd);
}

static int
p9_pipe(int *fd)
{
	return __pipe(fd);
}

static int
p9_create(const char *path, int mode, unsigned long perm)
{
	/*
	 * APEX's create() entry point is not exported by libap.a; the one
	 * in Harvey's libc bypasses APEX's fd table, so a write on the
	 * result fails EBADF.  Go through __open, which creates the file
	 * and registers the descriptor.
	 */
	return __open(path, O_WRONLY | O_CREAT | O_TRUNC, (int)perm);
}

static int
p9_remove(const char *path)
{
	return __remove(path);
}
#endif

/*
 * Namespaces.  rfork without RFPROC changes the calling Proc's mount
 * table in place, and a thread created with RFMEM is its own Proc, so a
 * worker can take a private copy without disturbing the server.  The
 * layout follows libc.h/lib9.h: RFNAMEG copies the parent's mounts,
 * MREPL replaces the target, MCREATE allows creating below it.
 */
enum {
	RFNAMEG = 1 << 0,
	MREPL   = 0x0000,
	MCREATE = 0x0004,
};

#ifdef PLAN9FRONT
static int
p9_rfork(int flags)
{
	return (int)plan9syscall6(SysRfork, flags, 0, 0, 0, 0, 0);
}

static int
p9_bind(const char *name, const char *old, int flags)
{
	return (int)plan9syscall6(SysBind, (long)name, (long)old, flags,
	    0, 0, 0);
}
#else
extern "C" int rfork(int);
/* Plan 9 bind; the POSIX socket entry is pbind() in libap. */
extern "C" int bind(char *, char *, int);
extern "C" int mount(int, int, const char *, int, const char *);

static int
p9_rfork(int flags)
{
	return rfork(flags);
}

static int
p9_bind(const char *name, const char *old, int flags)
{
	return bind((char *)name, (char *)old, flags);
}

static int
p9_mount(int fd, int afd, const char *old, int flag, const char *aname)
{
	return mount(fd, afd, old, flag, aname);
}
#endif

enum {
	P9OWRITE = 1,
	P9OTRUNC = 0x10,
	P9OCEXEC = 0x20,
};

static bool
p9readn(int fd, void *buf, size_t n)
{
	char *p = (char *)buf;

	while(n > 0){
		long r = p9_read(fd, p, (long)n);
		if(r <= 0)
			return false;
		p += r;
		n -= (size_t)r;
	}
	return true;
}

static bool
p9writen(int fd, const void *buf, size_t n)
{
	const char *p = (const char *)buf;

	while(n > 0){
		long r = p9_write(fd, p, (long)n);
		if(r <= 0)
			return false;
		p += r;
		n -= (size_t)r;
	}
	return true;
}

static std::string
p9errstr(void)
{
	char buf[256];

	memset(buf, 0, sizeof buf);
#ifdef PLAN9FRONT
	plan9syscall6(SysErrstr, (long)buf, sizeof buf - 1, 0, 0, 0, 0);
#else
	errstr(buf, sizeof buf - 1);
#endif
	return std::string(buf);
}

/* ------------------------------------------------------------------ */
/* 9P constants and wire helpers                                      */

enum {
	Tversion = 100, Rversion = 101,
	Tauth    = 102, Rauth    = 103,
	Tattach  = 104, Rattach  = 105,
	Terror   = 106, Rerror   = 107,
	Tflush   = 108, Rflush   = 109,
	Twalk    = 110, Rwalk    = 111,
	Topen    = 112, Ropen    = 113,
	Tcreate  = 114, Rcreate  = 115,
	Tread    = 116, Rread    = 117,
	Twrite   = 118, Rwrite   = 119,
	Tclunk   = 120, Rclunk   = 121,
	Tremove  = 122, Rremove  = 123,
	Tstat    = 124, Rstat    = 125,
	Twstat   = 126, Rwstat   = 127,
};

enum {
	QTFILE = 0x00,
	QTDIR  = 0x80,
	DMDIR  = 0x80000000u,
};

static const uint32_t kMsize = 8192;
static const size_t kMaxSrc = 1u << 20;
static const size_t kMaxOut = 1u << 20;
static const size_t kMaxJobs = 64;

struct In {
	const uint8_t *b;
	size_t n, i;
	bool ok;

	uint8_t u8()
	{
		if(i + 1 > n){ ok = false; return 0; }
		return b[i++];
	}
	uint16_t u16()
	{
		if(i + 2 > n){ ok = false; return 0; }
		uint16_t v = (uint16_t)b[i] | (uint16_t)b[i + 1] << 8;
		i += 2;
		return v;
	}
	uint32_t u32()
	{
		if(i + 4 > n){ ok = false; return 0; }
		uint32_t v = (uint32_t)b[i] | (uint32_t)b[i + 1] << 8 |
		    (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 3] << 24;
		i += 4;
		return v;
	}
	uint64_t u64()
	{
		uint64_t lo = u32();
		uint64_t hi = u32();
		return lo | hi << 32;
	}
	std::string str()
	{
		uint16_t l = u16();
		if(!ok || i + l > n){ ok = false; return std::string(); }
		std::string s((const char *)b + i, l);
		i += l;
		return s;
	}
};

struct Out {
	std::vector<uint8_t> b;

	Out() { b.resize(7); }
	void u8(uint8_t v) { b.push_back(v); }
	void u16(uint16_t v) { b.push_back(v); b.push_back(v >> 8); }
	void u32(uint32_t v)
	{
		for(int i = 0; i < 4; i++)
			b.push_back((uint8_t)(v >> (8 * i)));
	}
	void u64(uint64_t v)
	{
		for(int i = 0; i < 8; i++)
			b.push_back((uint8_t)(v >> (8 * i)));
	}
	void str(const std::string &s)
	{
		u16((uint16_t)s.size());
		b.insert(b.end(), s.begin(), s.end());
	}
	void data(const void *p, size_t n)
	{
		const uint8_t *c = (const uint8_t *)p;
		b.insert(b.end(), c, c + n);
	}
	void finish(uint8_t type, uint16_t tag)
	{
		uint32_t sz = (uint32_t)b.size();
		b[0] = sz; b[1] = sz >> 8; b[2] = sz >> 16; b[3] = sz >> 24;
		b[4] = type;
		b[5] = tag; b[6] = tag >> 8;
	}
};

/* ------------------------------------------------------------------ */
/* Jobs                                                               */

enum Kind {
	KRoot = 0,
	KClone,
	KJobDir,
	KCtl,
	KSrc,
	KOut,
	KErr,
	KVal,
	KStatus,
	KAuth,
};

static const char *kFileNames[] = {
	nullptr, nullptr, nullptr, "ctl", "src", "out", "err", "val", "status",
};

struct Job {
	uint32_t id = 0;
	std::string src, out, err, val;
	std::string status = "idle";
	std::string owner;		/* attach uname */
	std::string root;		/* workspace directory */
	int timeout = 5000;
	bool ns = false;		/* fs paths resolve in the worker namespace */
	bool app = false;		/* long-lived context on the app worker */
	bool resetctx = false;		/* drop the app context before the next run */
	bool removed = false;
	bool outTruncated = false;
	time_t mtime = 0;

	std::mutex mu;			/* protects the mutable fields */
	bool busy = false;		/* queued or running */
};

static std::map<uint32_t, std::unique_ptr<Job>> g_jobs;
static uint32_t g_nextJob = 1;
static int g_defaultTimeout = 5000;
static std::string g_baseRoot = "/tmp/vp98";
static std::string g_serverUser;	/* attach must name this user */
static bool g_authRequired;		/* require a factotum-authenticated attach */

/* A sync "run" defers its Rwrite until the worker finishes; start keeps
 * no tag.  g_pending/g_flushed implement the Tflush contract. */
struct RunReq {
	Job *j;
	uint16_t tag;
	uint32_t count;
	bool sync;
};
static std::deque<RunReq> g_queue;
static std::mutex g_qmu;
static std::condition_variable g_qcv;

/*
 * App jobs run on one dedicated isolate and keep their context across
 * runs, so globals and functions survive.  The map is only touched by
 * the app worker; reset asks it to drop the context on the next run.
 */
static std::deque<RunReq> g_appq;
static std::mutex g_appqmu;
static std::condition_variable g_appqcv;
static std::map<uint32_t, v8::Global<v8::Context>> g_appctx;
static std::mutex g_tagmu;
static std::set<uint16_t> g_pending;
static std::set<uint16_t> g_flushed;
static std::mutex g_wmu;		/* serializes 9P replies */
static int g_servefd = -1;
static const uint8_t RPending = 0xff;	/* dispatch: reply comes later */

static bool
writeReply(const Out &o)
{
	std::lock_guard<std::mutex> lk(g_wmu);
	if(g_servefd < 0)
		return false;
	return p9writen(g_servefd, o.b.data(), o.b.size());
}

static std::string
currentUser()
{
	char buf[64];
	long n;
	int fd;

	fd = p9_open("/dev/user", 0);
	if(fd < 0)
		return std::string();
	n = p9_read(fd, buf, sizeof buf - 1);
	p9_close(fd);
	if(n <= 0)
		return std::string();
	std::string s(buf, (size_t)n);
	while(!s.empty() && (s.back() == '\n' || s.back() == ' ' ||
	    s.back() == '\t'))
		s.pop_back();
	return s;
}

static bool
ensureDir(const std::string &path)
{
	if(mkdir(path.c_str(), 0700) == 0)
		return true;
	return errno == EEXIST;
}

static void
rmtree(const std::string &path)
{
	DIR *d = opendir(path.c_str());
	struct dirent *de;

	if(d == nullptr){
		remove(path.c_str());
		return;
	}
	while((de = readdir(d)) != nullptr){
		std::string p;
		struct stat st;

		if(strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
			continue;
		p = path + "/" + de->d_name;
		if(stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
			rmtree(p);
		else
			remove(p.c_str());
	}
	closedir(d);
	remove(path.c_str());
}

static Job *
jobById(uint32_t id)
{
	auto it = g_jobs.find(id);
	return it == g_jobs.end() ? nullptr : it->second.get();
}

static int
newJob(const std::string &owner)
{
	uint32_t id;
	std::string root;

	if(g_jobs.size() >= kMaxJobs)
		return -1;
	if(!ensureDir(g_baseRoot))
		return -1;
	id = g_nextJob++;
	root = g_baseRoot + "/" + std::to_string(id);
	if(!ensureDir(root))
		return -1;
	auto j = std::make_unique<Job>();
	j->id = id;
	j->owner = owner;
	j->root = root;
	j->timeout = g_defaultTimeout;
	j->mtime = time(nullptr);
	g_jobs[id] = std::move(j);
	return (int)id;
}

static uint64_t
dirPath(uint32_t id)
{
	return 0x1000 + (uint64_t)id * 16;
}

static uint64_t
filePath(uint32_t id, int kind)
{
	return dirPath(id) + (uint64_t)kind;
}

/* ------------------------------------------------------------------ */
/* V8                                                                 */

static std::unique_ptr<v8::Platform> g_platform;
static __thread v8::Isolate *g_iso;
static __thread v8::ArrayBuffer::Allocator *g_allocator;
static __thread Job *g_cur;

static std::string exceptionText(v8::Isolate *, v8::Local<v8::Context>,
    v8::TryCatch &);

/* ------------------------------------------------------------------ */
/* Workspace sandbox                                                  */

/*
 * The server knows the pool by its host path; a worker is chrooted to it,
 * so the same directory is "/" there.  Translate a job root for the
 * worker: /tmp/vp98/3 becomes /3.
 */
static std::string
namespacePath(const std::string &host)
{
	const std::string &base = g_baseRoot;
	size_t n;

	if(base.empty() || base == "/")
		return host;
	n = base.size();
	if(host.compare(0, n, base) == 0 && (host.size() == n || host[n] == '/')){
		std::string p = host.substr(n);
		return p.empty() ? "/" : p;
	}
	return host;
}

static bool
resolveJobPath(const std::string &rel, std::string &out, std::string &err)
{
	std::string root;

	if(g_cur == nullptr){
		err = "no current job";
		return false;
	}
	/*
	 * In namespace mode the worker's mount table is the sandbox: the
	 * root is whatever the worker bound, so absolute paths are how a
	 * job names things.  Relative paths are taken from that root too.
	 */
	if(g_cur->ns){
		if(rel.empty())
			out = "/";
		else if(rel[0] == '/')
			out = rel;
		else
			out = "/" + rel;
		return true;
	}
	root = namespacePath(g_cur->root);
	out = root;
	if(rel.empty())
		return true;
	if(rel[0] == '/'){
		err = "absolute paths are not allowed";
		return false;
	}
	size_t i = 0;
	while(i < rel.size()){
		while(i < rel.size() && rel[i] == '/')
			i++;
		size_t start = i;
		while(i < rel.size() && rel[i] != '/')
			i++;
		std::string c = rel.substr(start, i - start);
		if(c.empty() || c == ".")
			continue;
		if(c == ".."){
			if(out == root){
				err = "path escapes the workspace";
				return false;
			}
			out.erase(out.rfind('/'));
			continue;
		}
		out += "/";
		out += c;
	}
	return true;
}

static void
throwErr(v8::Isolate *iso, const std::string &msg)
{
	iso->ThrowException(v8::Exception::Error(
	    v8::String::NewFromUtf8(iso, msg.data(), v8::NewStringType::kNormal,
	    (int)msg.size()).ToLocalChecked()));
}

static void
setProp(v8::Isolate *iso, v8::Local<v8::Context> ctx, v8::Local<v8::Object> o,
    const char *key, v8::Local<v8::Value> value)
{
	o->Set(ctx, v8::String::NewFromUtf8(iso, key).ToLocalChecked(),
	    value).Check();
}

static bool
argString(v8::Isolate *iso, v8::Local<v8::Value> v, std::string &out)
{
	v8::String::Utf8Value u(iso, v);

	if(!v->IsString() || *u == nullptr)
		return false;
	out.assign(*u, u.length());
	return true;
}

static bool
fsPath(const v8::FunctionCallbackInfo<v8::Value> &info, std::string &path)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string rel, err;

	if(info.Length() < 1 || !argString(iso, info[0], rel)){
		throwErr(iso, "fs: path must be a string");
		return false;
	}
	if(!resolveJobPath(rel, path, err)){
		throwErr(iso, "fs: " + err);
		return false;
	}
	return true;
}

static std::string
baseName(const std::string &path)
{
	size_t slash = path.rfind('/');

	return slash == std::string::npos ? path : path.substr(slash + 1);
}

static void
fsReadCommon(const v8::FunctionCallbackInfo<v8::Value> &info, bool bytes)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string path, data;
	char buf[65536];

	if(!fsPath(info, path))
		return;
	int fd = open(path.c_str(), O_RDONLY);
	if(fd < 0){
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
		return;
	}
	for(;;){
		ssize_t n = read(fd, buf, sizeof buf);
		if(n < 0){
			int e = errno;
			close(fd);
			throwErr(iso, "fs: " + path + ": " + strerror(e));
			return;
		}
		if(n == 0)
			break;
		if(data.size() + (size_t)n > 64u * 1024 * 1024){
			close(fd);
			throwErr(iso, "fs: file too large (64 MiB limit)");
			return;
		}
		data.append(buf, (size_t)n);
	}
	close(fd);

	if(bytes){
		v8::Local<v8::ArrayBuffer> ab = v8::ArrayBuffer::New(iso,
		    data.size());
		if(!data.empty())
			memcpy(ab->Data(), data.data(), data.size());
		info.GetReturnValue().Set(ab);
		return;
	}
	info.GetReturnValue().Set(v8::String::NewFromUtf8(iso, data.data(),
	    v8::NewStringType::kNormal, (int)data.size()).ToLocalChecked());
}

static void
fsRead(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	fsReadCommon(info, false);
}

static void
fsReadBytes(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	fsReadCommon(info, true);
}

static void
fsWriteCommon(const v8::FunctionCallbackInfo<v8::Value> &info, bool append)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string path;
	const char *p = nullptr;
	size_t n = 0;
	ssize_t total = 0;
	int flags, fd;

	if(!fsPath(info, path))
		return;
	if(info.Length() < 2){
		throwErr(iso, "fs: write needs data");
		return;
	}
	if(info[1]->IsString()){
		v8::String::Utf8Value u(iso, info[1]);
		if(*u == nullptr){
			throwErr(iso, "fs: cannot encode string");
			return;
		}
		p = *u;
		n = u.length();
	}else if(info[1]->IsArrayBuffer()){
		v8::Local<v8::ArrayBuffer> ab = info[1].As<v8::ArrayBuffer>();
		p = (const char *)ab->Data();
		n = ab->ByteLength();
	}else if(info[1]->IsArrayBufferView()){
		v8::Local<v8::ArrayBufferView> av =
		    info[1].As<v8::ArrayBufferView>();
		v8::Local<v8::ArrayBufferBase> ab = av->GetBuffer();
		p = (const char *)ab->Data() + av->ByteOffset();
		n = av->ByteLength();
	}else{
		throwErr(iso, "fs: data must be a string, ArrayBuffer or view");
		return;
	}
	/*
	 * Open the existing file first.  A bound pipe or service is not
	 * creatable, and O_CREAT on it fails with EEXIST on 9front; only
	 * fall back to create when the name really is missing.
	 */
	flags = O_WRONLY | (append ? O_APPEND : O_TRUNC);
	fd = open(path.c_str(), flags);
	if(fd < 0 && errno != ENOENT)
		fd = open(path.c_str(), O_WRONLY);
	if(fd < 0 && errno == ENOENT)
		fd = open(path.c_str(), flags | O_CREAT, 0600);
	if(fd < 0){
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
		return;
	}
	while(n > 0){
		ssize_t w = write(fd, p, n);
		if(w <= 0){
			int e = errno;
			close(fd);
			throwErr(iso, "fs: " + path + ": " + strerror(e));
			return;
		}
		p += w;
		n -= (size_t)w;
		total += w;
	}
	close(fd);
	info.GetReturnValue().Set((double)total);
}

static void
fsWrite(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	fsWriteCommon(info, false);
}

static void
fsAppend(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	fsWriteCommon(info, true);
}

/*
 * Open file handles.  fs.read/fs.write open and close the file on every
 * call, which is fine for a workspace file but not for a channel: a
 * bound pipe or 9P service is a live duplex connection, and the open
 * itself can block or fail.  fs.open returns a handle whose read,
 * readbytes and write use one descriptor for the life of the handle,
 * the same way libdraw keeps the devdraw data file open.
 */
enum {
	kPumpMax	= 1<<20,	/* bytes queued by a pump */
	kPumpBuf	= 8192,
};

struct IoHandle;

/*
 * A pumped handle has one reader thread blocked in read(2).  The thread
 * only moves bytes into the queue; it never touches V8.  The worker
 * drains the queue from a timer or a task, so a page can wait for an
 * event without stopping its timers.  The pipe's kernel queue is the
 * first stage of backpressure; kPumpMax is the second.
 */
struct IoHandle {
	int fd = -1;
	std::mutex mu;
	std::condition_variable cv;	/* data or eof */
	std::condition_variable space;	/* queue room */
	std::vector<unsigned char> q;
	size_t qoff = 0;
	bool eof = false;
	bool pumping = false;
	bool pump_ready = false;
	int pump_pid = 0;
	uint32_t owner = 0;
	volatile sig_atomic_t stop = 0;
	std::thread pump;
};

static std::mutex g_iomu;
static std::map<uint32_t, std::set<IoHandle*>> g_iohands;
static thread_local IoHandle *g_pump;

extern "C" int notify(void (*)(void*, char*));
extern "C" int noted(int);

enum {
	IoNCont	= 0,
	IoNDflt	= 1,
};

static IoHandle*
ioHandle(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Object> self = info.This();
	IoHandle *h;

	if(self.IsEmpty() || self->InternalFieldCount() < 1){
		throwErr(iso, "io: not a handle");
		return nullptr;
	}
	h = (IoHandle *)self->GetAlignedPointerFromInternalField(0,
	    v8::kEmbedderDataTypeTagDefault);
	if(h == nullptr || h->fd < 0){
		throwErr(iso, "io: handle is closed");
		return nullptr;
	}
	return h;
}

/*
 * Stop a blocked pump read.  Plan 9 has no poll, so the reader is
 * interrupted with a note and noted(NCONT), which makes the pending
 * read return "interrupted" instead of restarting it.  #p is the
 * process device; /proc is only a fallback for namespaces that lack it.
 */
static void
ioPostnote(int pid)
{
	char path[64], note[] = "pumpdie";
	int f;

	snprintf(path, sizeof path, "#p/%d/note", pid);
	f = p9_open(path, 1);
	if(f < 0){
		snprintf(path, sizeof path, "/proc/%d/note", pid);
		f = p9_open(path, 1);
	}
	if(f >= 0){
		p9_write(f, note, (long)(sizeof note - 1));
		p9_close(f);
	}
}

static void
ioPumpNote(void*, char *msg)
{
	if(g_pump != nullptr && strncmp(msg, "pumpdie", 7) == 0){
		g_pump->stop = 1;
		noted(IoNCont);
	}
	noted(IoNDflt);
}

static void
ioPump(IoHandle *h)
{
	char buf[kPumpBuf];
	ssize_t n;

	g_pump = h;
	notify(ioPumpNote);
	{
		std::lock_guard<std::mutex> lk(h->mu);
		h->pump_pid = getpid();
		h->pump_ready = true;
	}
	h->cv.notify_all();

	for(;;){
		{
			std::unique_lock<std::mutex> lk(h->mu);
			while(!h->stop && h->q.size() - h->qoff >= kPumpMax)
				h->space.wait(lk);
			if(h->stop)
				break;
		}
		n = read(h->fd, buf, sizeof buf);
		if(n <= 0){
			if(n < 0 && errno == EINTR && !h->stop)
				continue;
			std::lock_guard<std::mutex> lk(h->mu);
			h->eof = true;
			h->cv.notify_all();
			break;
		}
		{
			std::lock_guard<std::mutex> lk(h->mu);
			h->q.insert(h->q.end(), buf, buf + n);
		}
		h->cv.notify_all();
	}
	{
		std::lock_guard<std::mutex> lk(h->mu);
		h->eof = true;
	}
	h->cv.notify_all();
}

static void
ioPumpStart(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	IoHandle *h = ioHandle(info);

	if(h == nullptr)
		return;
	{
		std::lock_guard<std::mutex> lk(h->mu);
		if(h->pumping)
			return;
		h->pumping = true;
		h->pump_ready = false;
		h->stop = 0;
		h->eof = false;
	}
	h->pump = std::thread(ioPump, h);
	std::unique_lock<std::mutex> lk(h->mu);
	h->cv.wait(lk, [&]{ return h->pump_ready || h->eof; });
}

static void
ioPumpStop(IoHandle *h)
{
	int pid = 0;

	{
		std::unique_lock<std::mutex> lk(h->mu);
		if(!h->pumping)
			return;
		h->stop = 1;
		h->space.notify_all();
		h->cv.notify_all();
		pid = h->pump_pid;
	}
	if(pid > 0)
		ioPostnote(pid);
	if(h->pump.joinable())
		h->pump.join();
	std::lock_guard<std::mutex> lk(h->mu);
	h->pumping = false;
}

static void
ioUntrack(IoHandle *h)
{
	std::lock_guard<std::mutex> lk(g_iomu);
	auto it = g_iohands.find(h->owner);
	if(it == g_iohands.end())
		return;
	it->second.erase(h);
	if(it->second.empty())
		g_iohands.erase(it);
}

/*
 * A context reset drops its JS objects without running close().  The
 * handles it opened must be stopped here, or their pumps keep reading
 * the page channel and steal the next session's messages.
 */
static void
closeJobHandles(uint32_t id)
{
	std::vector<IoHandle*> v;

	{
		std::lock_guard<std::mutex> lk(g_iomu);
		auto it = g_iohands.find(id);
		if(it == g_iohands.end())
			return;
		for(IoHandle *h : it->second)
			v.push_back(h);
		g_iohands.erase(it);
	}
	for(IoHandle *h : v){
		ioPumpStop(h);
		if(h->fd >= 0){
			close(h->fd);
			h->fd = -1;
		}
		delete h;
	}
}

static bool
ioData(v8::Isolate *iso, v8::Local<v8::Value> v, const char *&p, size_t &n)
{
	if(v->IsString()){
		v8::String::Utf8Value u(iso, v);
		if(*u == nullptr){
			throwErr(iso, "io: cannot encode string");
			return false;
		}
		p = *u;
		n = u.length();
		return true;
	}
	if(v->IsArrayBuffer()){
		v8::Local<v8::ArrayBuffer> ab = v.As<v8::ArrayBuffer>();
		p = (const char *)ab->Data();
		n = ab->ByteLength();
		return true;
	}
	if(v->IsArrayBufferView()){
		v8::Local<v8::ArrayBufferView> av = v.As<v8::ArrayBufferView>();
		v8::Local<v8::ArrayBufferBase> ab = av->GetBuffer();
		p = (const char *)ab->Data() + av->ByteOffset();
		n = av->ByteLength();
		return true;
	}
	throwErr(iso, "io: data must be a string, ArrayBuffer or view");
	return false;
}

static void
ioWrite(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	const char *p = nullptr;
	size_t n = 0;
	double total = 0;
	IoHandle *h = ioHandle(info);

	if(h == nullptr)
		return;
	if(info.Length() < 1 || !ioData(iso, info[0], p, n))
		return;
	while(n > 0){
		ssize_t w = write(h->fd, p, n);
		if(w <= 0){
			throwErr(iso, "io: write: " + std::string(strerror(errno)));
			return;
		}
		p += w;
		n -= (size_t)w;
		total += (double)w;
	}
	info.GetReturnValue().Set(total);
}

static void
ioReadCommon(const v8::FunctionCallbackInfo<v8::Value> &info, bool bytes)
{
	v8::Isolate *iso = info.GetIsolate();
	IoHandle *h = ioHandle(info);
	int n = 4096, timeout = -1;
	char *buf;
	ssize_t r;
	bool pumped;

	if(h == nullptr)
		return;
	if(info.Length() >= 1 && info[0]->IsNumber())
		n = (int)info[0].As<v8::Number>()->Value();
	if(info.Length() >= 2 && info[1]->IsNumber())
		timeout = (int)info[1].As<v8::Number>()->Value();
	if(n <= 0 || n > 16 * 1024 * 1024){
		throwErr(iso, "io: bad read size");
		return;
	}
	buf = (char *)malloc((size_t)n);
	if(buf == nullptr){
		throwErr(iso, "io: out of memory");
		return;
	}
	{
		std::lock_guard<std::mutex> lk(h->mu);
		pumped = h->pumping;
	}
	if(pumped){
		std::unique_lock<std::mutex> lk(h->mu);
		auto data = [&]{ return h->q.size() > h->qoff || h->eof; };
		if(timeout != 0){
			if(timeout < 0)
				h->cv.wait(lk, data);
			else
				h->cv.wait_for(lk,
				    std::chrono::milliseconds(timeout), data);
		}
		size_t avail = h->q.size() - h->qoff;
		size_t take = (size_t)n < avail ? (size_t)n : avail;
		if(take > 0){
			memcpy(buf, h->q.data() + h->qoff, take);
			h->qoff += take;
			if(h->qoff == h->q.size()){
				h->q.clear();
				h->qoff = 0;
			}else if(h->qoff >= 65536 &&
			    h->qoff * 2 >= h->q.size()){
				h->q.erase(h->q.begin(),
				    h->q.begin() + h->qoff);
				h->qoff = 0;
			}
			h->space.notify_all();
		}
		r = (ssize_t)take;
	}else{
		r = read(h->fd, buf, (size_t)n);
		if(r < 0){
			int e = errno;
			free(buf);
			throwErr(iso, "io: read: " +
			    std::string(strerror(e)));
			return;
		}
	}
	if(bytes){
		v8::Local<v8::ArrayBuffer> ab = v8::ArrayBuffer::New(iso,
		    (size_t)r);
		if(r > 0)
			memcpy(ab->Data(), buf, (size_t)r);
		info.GetReturnValue().Set(ab);
	}else{
		info.GetReturnValue().Set(v8::String::NewFromUtf8(iso, buf,
		    v8::NewStringType::kNormal, (int)r).ToLocalChecked());
	}
	free(buf);
}

static void
ioRead(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	ioReadCommon(info, false);
}

static void
ioReadBytes(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	ioReadCommon(info, true);
}

static void
ioClose(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Local<v8::Object> self = info.This();
	IoHandle *h;

	if(self.IsEmpty() || self->InternalFieldCount() < 1)
		return;
	h = (IoHandle *)self->GetAlignedPointerFromInternalField(0,
	    v8::kEmbedderDataTypeTagDefault);
	if(h == nullptr)
		return;
	ioPumpStop(h);
	if(h->fd >= 0)
		close(h->fd);
	h->fd = -1;
	ioUntrack(h);
	self->SetAlignedPointerInInternalField(0, nullptr,
	    v8::kEmbedderDataTypeTagDefault);
	delete h;
}

static void
fsOpen(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string path, mode = "r";
	int flags, fd;
	IoHandle *h;
	v8::Local<v8::ObjectTemplate> tmpl;
	v8::Local<v8::Object> obj;

	if(!fsPath(info, path))
		return;
	if(info.Length() >= 2 && !argString(iso, info[1], mode)){
		throwErr(iso, "fs: open mode must be a string");
		return;
	}
	if(mode == "r")
		flags = O_RDONLY;
	else if(mode == "w")
		flags = O_WRONLY | O_TRUNC;
	else if(mode == "a")
		flags = O_WRONLY | O_APPEND;
	else if(mode == "r+" || mode == "rw")
		flags = O_RDWR;
	else if(mode == "w+")
		flags = O_RDWR | O_TRUNC;
	else{
		throwErr(iso, "fs: unknown open mode " + mode);
		return;
	}
	fd = open(path.c_str(), flags);
	if(fd < 0){
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
		return;
	}
	h = new IoHandle;
	h->fd = fd;
	h->owner = g_cur != nullptr ? g_cur->id : 0;
	{
		std::lock_guard<std::mutex> lk(g_iomu);
		g_iohands[h->owner].insert(h);
	}

	tmpl = v8::ObjectTemplate::New(iso);
	tmpl->SetInternalFieldCount(1);
	tmpl->Set(iso, "read", v8::FunctionTemplate::New(iso, ioRead));
	tmpl->Set(iso, "readbytes",
	    v8::FunctionTemplate::New(iso, ioReadBytes));
	tmpl->Set(iso, "write", v8::FunctionTemplate::New(iso, ioWrite));
	tmpl->Set(iso, "pump", v8::FunctionTemplate::New(iso, ioPumpStart));
	tmpl->Set(iso, "close", v8::FunctionTemplate::New(iso, ioClose));
	obj = tmpl->NewInstance(iso->GetCurrentContext()).ToLocalChecked();
	obj->SetAlignedPointerInInternalField(0, h,
	    v8::kEmbedderDataTypeTagDefault);
	info.GetReturnValue().Set(obj);
}

static void
fsList(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Context> ctx = iso->GetCurrentContext();
	std::string path;
	std::vector<std::string> names;
	struct dirent *de;
	DIR *d;

	if(!fsPath(info, path))
		return;
	d = opendir(path.c_str());
	if(d == nullptr){
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
		return;
	}
	while((de = readdir(d)) != nullptr){
		if(strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
			continue;
		names.push_back(de->d_name);
	}
	closedir(d);
	v8::Local<v8::Array> arr = v8::Array::New(iso, names.size());
	for(size_t i = 0; i < names.size(); i++)
		arr->Set(ctx, (uint32_t)i, v8::String::NewFromUtf8(iso,
		    names[i].c_str()).ToLocalChecked()).Check();
	info.GetReturnValue().Set(arr);
}

static void
fsStat(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Context> ctx = iso->GetCurrentContext();
	std::string path;
	struct stat st;

	if(!fsPath(info, path))
		return;
	if(stat(path.c_str(), &st) < 0){
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
		return;
	}
	v8::Local<v8::Object> o = v8::Object::New(iso);
	setProp(iso, ctx, o, "name", v8::String::NewFromUtf8(iso,
	    baseName(path).c_str()).ToLocalChecked());
	setProp(iso, ctx, o, "path", v8::String::NewFromUtf8(iso,
	    path.c_str()).ToLocalChecked());
	setProp(iso, ctx, o, "size", v8::Number::New(iso, (double)st.st_size));
	setProp(iso, ctx, o, "mode",
	    v8::Integer::New(iso, st.st_mode & 07777));
	setProp(iso, ctx, o, "isdir",
	    v8::Boolean::New(iso, S_ISDIR(st.st_mode)));
	setProp(iso, ctx, o, "mtime",
	    v8::Number::New(iso, (double)st.st_mtime));
	info.GetReturnValue().Set(o);
}

static void
fsExists(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	std::string path;
	struct stat st;

	if(!fsPath(info, path))
		return;
	info.GetReturnValue().Set(stat(path.c_str(), &st) == 0);
}

static void
fsMkdir(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string path;

	if(!fsPath(info, path))
		return;
	if(mkdir(path.c_str(), 0700) < 0)
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
}

static void
fsRemove(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string path;

	if(!fsPath(info, path))
		return;
	if(remove(path.c_str()) < 0)
		throwErr(iso, "fs: " + path + ": " + strerror(errno));
}

static void
fsRoot(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();

	std::string root;
	if(g_cur != nullptr)
		root = g_cur->ns ? "/" : namespacePath(g_cur->root);
	info.GetReturnValue().Set(v8::String::NewFromUtf8(iso,
	    root.c_str()).ToLocalChecked());
}

/* ------------------------------------------------------------------ */
/* ULE-inspired timer/task scheduler                                  */
/*
 * This follows the design in "ULE: A Modern Scheduler For FreeBSD"
 * (Roberson, 2003) and FreeBSD's sched_ule.c, reduced to the one run
 * queue a single-threaded server has.
 *
 * - Interactivity score in [0,100] from voluntary sleep and run time:
 *     run  > slp: 50 + (50 - slp / (run/50))
 *     slp  > run: run / (slp/50)
 *     equal:      50 (0 if both are zero)
 *   History is decayed when slp+run exceeds 5 seconds.
 * - Score below 30 is interactive; interactive tasks are queued in
 *   "current", the rest in "next".  Current is picked to empty, then the
 *   two queues switch, so every runnable task is reached once per switch.
 * - Interactive tasks get the minimum slice (10 ms); batch tasks get up
 *   to 140 ms, scaled by their score.  A callback that overruns its slice
 *   is charged the runtime (lowering its score) and starts in "next".
 * - Nice (-20..20, sched.nice) is added to the score, as in sched_ule.
 */

enum {
	kInteractMax = 100,
	kInteractHalf = 50,
	kInteractThresh = 30,
};

static const int64_t kSlpRunMaxNs = 5LL * 1000 * 1000 * 1000;
static const int64_t kSliceMinNs = 10LL * 1000 * 1000;
static const int64_t kSliceMaxNs = 140LL * 1000 * 1000;

struct Task {
	int id = 0;
	int64_t deadline = 0;		/* ns, monotonic */
	int64_t period = 0;		/* ns, 0 = one shot */
	int64_t slptime = 0;		/* voluntary sleep, ns */
	int64_t runtime = 0;		/* ticks on cpu, ns */
	int64_t lastActive = 0;		/* end of the last run / creation */
	int64_t sliceUsed = 0;
	int nice = 0;
	bool alive = true;
	bool runnable = false;
	bool rt = false;		/* realtime/interrupt class */
	bool overSlice = false;
	bool gen = false;		/* queue generation it was put in */
	v8::Global<v8::Function> fn;
	std::vector<v8::Global<v8::Value>> args;
};

struct TimerState {
	std::vector<std::unique_ptr<Task>> tasks;
	int nextTask = 1;
	bool currentGen = false;
};
static __thread TimerState *g_ts;

static int64_t
nowNs()
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(
	    std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void
clearTasks()
{
	for(auto &t : g_ts->tasks){
		if(!t->fn.IsEmpty())
			t->fn.Reset();
		for(auto &a : t->args)
			a.Reset();
	}
	g_ts->tasks.clear();
	g_ts->currentGen = false;
}

static int
interactScore(const Task &t)
{
	int64_t run = t.runtime, slp = t.slptime;

	if(run > slp){
		int64_t div = run / kInteractHalf;
		if(div < 1)
			div = 1;
		return kInteractHalf +
		    (kInteractHalf - (int)(slp / div));
	}
	if(slp > run){
		int64_t div = slp / kInteractHalf;
		if(div < 1)
			div = 1;
		return (int)(run / div);
	}
	return run != 0 ? kInteractHalf : 0;
}

static void
interactUpdate(Task &t)
{
	int64_t sum = t.slptime + t.runtime;

	if(sum < kSlpRunMaxNs)
		return;
	if(sum > 2 * kSlpRunMaxNs){
		if(t.runtime > t.slptime){
			t.runtime = kSlpRunMaxNs;
			t.slptime = 1;
		}else{
			t.slptime = kSlpRunMaxNs;
			t.runtime = 1;
		}
		return;
	}
	if(sum > (kSlpRunMaxNs / 5) * 6){
		t.runtime /= 2;
		t.slptime /= 2;
		return;
	}
	t.runtime = (t.runtime / 5) * 4;
	t.slptime = (t.slptime / 5) * 4;
}

static int
taskScore(const Task &t)
{
	int score = interactScore(t) + t.nice;

	if(score < 0)
		score = 0;
	if(score > kInteractMax)
		score = kInteractMax;
	return score;
}

static bool
taskInteractive(const Task &t)
{
	return !t.rt && taskScore(t) < kInteractThresh;
}

static int
taskPriority(const Task &t)
{
	int score;

	if(t.rt)
		return 10;
	score = taskScore(t);
	if(score < kInteractThresh)
		return 60 + score * 40 / kInteractThresh;
	return 100 + (score - kInteractThresh) * 100 /
	    (kInteractMax - kInteractThresh);
}

static int64_t
taskSlice(const Task &t)
{
	int score;

	if(t.rt)
		return 0;
	score = taskScore(t);
	if(score < kInteractThresh)
		return kSliceMinNs;
	return kSliceMinNs + (kSliceMaxNs - kSliceMinNs) *
	    (score - kInteractThresh) / (kInteractMax - kInteractThresh);
}

static void
makeRunnable(Task &t)
{
	int64_t sleep;

	if(t.runnable)
		return;
	sleep = t.deadline - t.lastActive;
	if(sleep > 0)
		t.slptime += sleep;
	interactUpdate(t);
	t.runnable = true;
	if(t.rt || taskInteractive(t))
		t.gen = g_ts->currentGen;
	else
		t.gen = !g_ts->currentGen;
	if(t.overSlice){
		t.gen = !g_ts->currentGen;
		t.overSlice = false;
	}
}

static void
updateRunnable(int64_t now)
{
	for(auto &tp : g_ts->tasks){
		Task &t = *tp;

		if(t.alive && !t.runnable && t.deadline <= now)
			makeRunnable(t);
	}
}

static bool
better(const Task &a, const Task &b)
{
	int pa = taskPriority(a), pb = taskPriority(b);

	if(pa != pb)
		return pa < pb;
	if(a.deadline != b.deadline)
		return a.deadline < b.deadline;
	return a.id < b.id;
}

static Task *
pickReady()
{
	Task *best = nullptr;

	for(auto &tp : g_ts->tasks){
		Task &t = *tp;
		if(!t.alive || !t.runnable || !t.rt)
			continue;
		if(best == nullptr || better(t, *best))
			best = &t;
	}
	if(best != nullptr)
		return best;

	for(int pass = 0; pass < 2; pass++){
		best = nullptr;
		for(auto &tp : g_ts->tasks){
			Task &t = *tp;
			if(!t.alive || !t.runnable || t.rt)
				continue;
			if(t.gen != g_ts->currentGen)
				continue;
			if(best == nullptr || better(t, *best))
				best = &t;
		}
		if(best != nullptr)
			return best;
		for(auto &tp : g_ts->tasks){
			if(tp->alive && tp->runnable && !tp->rt){
				g_ts->currentGen = !g_ts->currentGen;
				break;
			}
		}
	}
	return nullptr;
}

static bool
haveTasks()
{
	for(auto &t : g_ts->tasks)
		if(t->alive)
			return true;
	return false;
}

static int64_t
nextDeadline()
{
	int64_t best = INT64_MAX;

	for(auto &t : g_ts->tasks)
		if(t->alive && t->deadline < best)
			best = t->deadline;
	return best;
}

static void
timerNew(const v8::FunctionCallbackInfo<v8::Value> &info, bool interval)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Context> ctx = iso->GetCurrentContext();
	double ms = 0;
	int64_t now = nowNs();

	if(info.Length() < 1 || !info[0]->IsFunction()){
		throwErr(iso, "timer: first argument must be a function");
		return;
	}
	if(info.Length() > 1 && info[1]->IsNumber())
		ms = info[1]->NumberValue(ctx).FromMaybe(0);
	if(ms < 0)
		ms = 0;
	if(ms > 3600000)
		ms = 3600000;

	auto t = std::make_unique<Task>();
	t->id = g_ts->nextTask++;
	t->deadline = now + (int64_t)(ms * 1000000.0);
	t->lastActive = now;
	t->period = interval ? (int64_t)(std::max(1.0, ms) * 1000000.0) : 0;
	t->rt = ms <= 1;
	t->gen = g_ts->currentGen;
	t->fn.Reset(iso, info[0].As<v8::Function>());
	for(int i = 2; i < info.Length(); i++)
		t->args.emplace_back(iso, info[i]);
	g_ts->tasks.push_back(std::move(t));
	info.GetReturnValue().Set(g_ts->tasks.back()->id);
}

static void
jsSetTimeout(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	timerNew(info, false);
}

static void
jsSetInterval(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	timerNew(info, true);
}

static void
jsSetImmediate(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	timerNew(info, false);
}

static Task *
taskById(int id)
{
	for(auto &tp : g_ts->tasks)
		if(tp->id == id)
			return tp.get();
	return nullptr;
}

static void
jsClearTimer(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	int id;

	if(info.Length() < 1 || !info[0]->IsNumber()){
		throwErr(info.GetIsolate(), "clearTimeout: need a timer id");
		return;
	}
	id = (int)info[0]->Int32Value(info.GetIsolate()->GetCurrentContext())
	    .FromMaybe(0);
	Task *t = taskById(id);
	if(t == nullptr)
		return;
	t->alive = false;
	t->fn.Reset();
	for(auto &a : t->args)
		a.Reset();
}

static void
jsQueueMicrotask(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();

	if(info.Length() < 1 || !info[0]->IsFunction()){
		throwErr(iso, "queueMicrotask: need a function");
		return;
	}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
	iso->EnqueueMicrotask(info[0].As<v8::Function>());
#pragma clang diagnostic pop
}

static void
jsSchedStats(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Context> ctx = iso->GetCurrentContext();
	int rt = 0, interactive = 0, batch = 0;

	for(auto &t : g_ts->tasks){
		if(!t->alive)
			continue;
		if(t->rt)
			rt++;
		else if(taskInteractive(*t))
			interactive++;
		else
			batch++;
	}
	v8::Local<v8::Object> o = v8::Object::New(iso);
	setProp(iso, ctx, o, "tasks",
	    v8::Integer::New(iso, rt + interactive + batch));
	setProp(iso, ctx, o, "realtime", v8::Integer::New(iso, rt));
	setProp(iso, ctx, o, "interactive",
	    v8::Integer::New(iso, interactive));
	setProp(iso, ctx, o, "batch", v8::Integer::New(iso, batch));
	info.GetReturnValue().Set(o);
}

static void
jsSchedTask(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Context> ctx = iso->GetCurrentContext();
	Task *t;

	if(info.Length() < 1 || !info[0]->IsNumber()){
		throwErr(iso, "sched.task: need a timer id");
		return;
	}
	t = taskById((int)info[0]->Int32Value(ctx).FromMaybe(0));
	if(t == nullptr){
		info.GetReturnValue().Set(v8::Undefined(iso));
		return;
	}
	v8::Local<v8::Object> o = v8::Object::New(iso);
	setProp(iso, ctx, o, "id", v8::Integer::New(iso, t->id));
	setProp(iso, ctx, o, "score", v8::Integer::New(iso, taskScore(*t)));
	setProp(iso, ctx, o, "prio", v8::Integer::New(iso, taskPriority(*t)));
	setProp(iso, ctx, o, "slice",
	    v8::Number::New(iso, (double)taskSlice(*t) / 1e6));
	setProp(iso, ctx, o, "runtime",
	    v8::Number::New(iso, (double)t->runtime / 1e6));
	setProp(iso, ctx, o, "slptime",
	    v8::Number::New(iso, (double)t->slptime / 1e6));
	setProp(iso, ctx, o, "nice", v8::Integer::New(iso, t->nice));
	setProp(iso, ctx, o, "alive", v8::Boolean::New(iso, t->alive));
	setProp(iso, ctx, o, "class", v8::String::NewFromUtf8(iso,
	    t->rt ? "realtime" : taskInteractive(*t) ?
	    "interactive" : "batch").ToLocalChecked());
	info.GetReturnValue().Set(o);
}

static void
jsSchedNice(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	v8::Local<v8::Context> ctx = iso->GetCurrentContext();
	Task *t;
	int n;

	if(info.Length() < 2 || !info[0]->IsNumber() || !info[1]->IsNumber()){
		throwErr(iso, "sched.nice: need (timer id, nice)");
		return;
	}
	t = taskById((int)info[0]->Int32Value(ctx).FromMaybe(0));
	if(t == nullptr){
		throwErr(iso, "sched.nice: no such timer");
		return;
	}
	n = (int)info[1]->Int32Value(ctx).FromMaybe(0);
	if(n < -20)
		n = -20;
	if(n > 20)
		n = 20;
	t->nice = n;
}

static void
jsSchedNow(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	info.GetReturnValue().Set(v8::Number::New(info.GetIsolate(),
	    (double)(nowNs() / 1000000)));
}

static std::string
runTimers(v8::Local<v8::Context> ctx, int64_t startNs, int timeout)
{
	int64_t budget = (int64_t)timeout * 1000000;

	for(;;){
		g_iso->PerformMicrotaskCheckpoint();
		if(g_iso->IsExecutionTerminating()){
			g_iso->CancelTerminateExecution();
			return "timeout after " + std::to_string(timeout) + "ms\n";
		}
		int64_t now = nowNs();
		if(now - startNs >= budget)
			return "timeout after " + std::to_string(timeout) + "ms\n";
		if(!haveTasks())
			return std::string();
		updateRunnable(now);
		Task *t = pickReady();
		if(t == nullptr){
			int64_t next = nextDeadline();
			int64_t sleep = next > now ? next - now : 0;
			if(sleep > 20000000)
				sleep = 20000000;
			if(sleep > 0)
				std::this_thread::sleep_for(
				    std::chrono::nanoseconds(sleep));
			continue;
		}

		v8::TryCatch tryc(g_iso);
		v8::Local<v8::Function> fn = t->fn.Get(g_iso);
		std::vector<v8::Local<v8::Value>> argv;
		for(auto &a : t->args)
			argv.push_back(a.Get(g_iso));
		int64_t before = nowNs();
		v8::MaybeLocal<v8::Value> r = fn->Call(ctx,
		    v8::Undefined(g_iso), (int)argv.size(),
		    argv.empty() ? nullptr : argv.data());
		int64_t after = nowNs();
		int64_t ran = after - before;
		int64_t slice = taskSlice(*t);

		t->runtime += ran;
		t->sliceUsed += ran;
		interactUpdate(*t);
		if(slice > 0 && ran > slice)
			t->overSlice = true;
		t->runnable = false;
		t->lastActive = after;

		if(r.IsEmpty() || tryc.HasCaught()){
			std::string e;
			if(g_iso->IsExecutionTerminating()){
				g_iso->CancelTerminateExecution();
				tryc.Reset();
				return "timeout after " +
				    std::to_string(timeout) + "ms\n";
			}
			e = exceptionText(g_iso, ctx, tryc);
			tryc.Reset();
			return e;
		}
		tryc.Reset();

		if(t->period > 0){
			t->deadline += t->period;
			if(t->deadline <= after)
				t->deadline = after + t->period;
		}else{
			t->alive = false;
			t->fn.Reset();
			for(auto &a : t->args)
				a.Reset();
		}
	}
}

static void
printCallback(const v8::FunctionCallbackInfo<v8::Value> &info)
{
	v8::Isolate *iso = info.GetIsolate();
	std::string line;

	if(g_cur == nullptr)
		return;
	for(int i = 0; i < info.Length(); i++){
		if(i > 0)
			line += ' ';
		v8::String::Utf8Value u(iso, info[i]);
		if(*u != nullptr)
			line += *u;
	}
	line += '\n';
	std::lock_guard<std::mutex> lk(g_cur->mu);
	if(g_cur->out.size() + line.size() > kMaxOut){
		if(!g_cur->outTruncated){
			g_cur->out += "\n[output truncated]\n";
			g_cur->outTruncated = true;
		}
		return;
	}
	g_cur->out += line;
}

static v8::Local<v8::Context>
makeContext(v8::Isolate *iso)
{
	v8::Local<v8::ObjectTemplate> global = v8::ObjectTemplate::New(iso);
	v8::Local<v8::ObjectTemplate> fs = v8::ObjectTemplate::New(iso);
	v8::Local<v8::ObjectTemplate> sched = v8::ObjectTemplate::New(iso);

	global->Set(iso, "print", v8::FunctionTemplate::New(iso, printCallback));
	global->Set(iso, "setTimeout",
	    v8::FunctionTemplate::New(iso, jsSetTimeout));
	global->Set(iso, "setInterval",
	    v8::FunctionTemplate::New(iso, jsSetInterval));
	global->Set(iso, "setImmediate",
	    v8::FunctionTemplate::New(iso, jsSetImmediate));
	global->Set(iso, "clearTimeout",
	    v8::FunctionTemplate::New(iso, jsClearTimer));
	global->Set(iso, "clearInterval",
	    v8::FunctionTemplate::New(iso, jsClearTimer));
	global->Set(iso, "queueMicrotask",
	    v8::FunctionTemplate::New(iso, jsQueueMicrotask));

	fs->Set(iso, "read", v8::FunctionTemplate::New(iso, fsRead));
	fs->Set(iso, "readbytes", v8::FunctionTemplate::New(iso, fsReadBytes));
	fs->Set(iso, "write", v8::FunctionTemplate::New(iso, fsWrite));
	fs->Set(iso, "append", v8::FunctionTemplate::New(iso, fsAppend));
	fs->Set(iso, "open", v8::FunctionTemplate::New(iso, fsOpen));
	fs->Set(iso, "list", v8::FunctionTemplate::New(iso, fsList));
	fs->Set(iso, "stat", v8::FunctionTemplate::New(iso, fsStat));
	fs->Set(iso, "exists", v8::FunctionTemplate::New(iso, fsExists));
	fs->Set(iso, "mkdir", v8::FunctionTemplate::New(iso, fsMkdir));
	fs->Set(iso, "remove", v8::FunctionTemplate::New(iso, fsRemove));
	fs->Set(iso, "root", v8::FunctionTemplate::New(iso, fsRoot));
	global->Set(iso, "fs", fs);

	sched->Set(iso, "stats", v8::FunctionTemplate::New(iso, jsSchedStats));
	sched->Set(iso, "task", v8::FunctionTemplate::New(iso, jsSchedTask));
	sched->Set(iso, "nice", v8::FunctionTemplate::New(iso, jsSchedNice));
	sched->Set(iso, "now", v8::FunctionTemplate::New(iso, jsSchedNow));
	global->Set(iso, "sched", sched);

	return v8::Context::New(iso, nullptr, global);
}

static std::string
exceptionText(v8::Isolate *iso, v8::Local<v8::Context> ctx, v8::TryCatch &tryc)
{
	std::string s;
	v8::Local<v8::Value> ex = tryc.Exception();

	if(!ex.IsEmpty()){
		v8::String::Utf8Value u(iso, ex);
		if(*u != nullptr)
			s = *u;
	}
	v8::Local<v8::Object> obj;
	if(!ex.IsEmpty() && ex->ToObject(ctx).ToLocal(&obj)){
		v8::Local<v8::Value> st;
		if(obj->Get(ctx, v8::String::NewFromUtf8Literal(iso, "stack"))
		    .ToLocal(&st) && !st->IsUndefined()){
			v8::String::Utf8Value su(iso, st);
			if(*su != nullptr){
				s += "\n";
				s += *su;
			}
		}
	}
	if(s.empty())
		s = "script failed";
	if(s.back() != '\n')
		s += '\n';
	return s;
}

static bool
v8init()
{
	g_platform = v8::platform::NewSingleThreadedDefaultPlatform();
	if(!g_platform){
		fprintf(stderr, "vp98: cannot create V8 platform\n");
		return false;
	}
	v8::V8::InitializePlatform(g_platform.get());
	if(!v8::V8::Initialize()){
		fprintf(stderr, "vp98: V8::Initialize failed\n");
		return false;
	}
	return true;
}

static std::mutex g_readymu;
static std::condition_variable g_readycv;
static int g_ready, g_failed;

static void
runScript(Job &j, const std::string &src, int timeout)
{
	auto start = std::chrono::steady_clock::now();
	int64_t startNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
	    start.time_since_epoch()).count();
	std::string err, val;
	v8::Isolate *iso = g_iso;

	g_cur = &j;
	/* A previous job may have been terminated by its watchdog; the
	 * request must not leak into this execution. */
	iso->CancelTerminateExecution();
	clearTasks();

	std::mutex mu;
	std::condition_variable cv;
	bool finished = false;

	std::thread watchdog([&] {
		std::unique_lock<std::mutex> lk(mu);
		if(!cv.wait_for(lk, std::chrono::milliseconds(timeout),
		    [&] { return finished; }))
			iso->TerminateExecution();
	});

	{
		v8::Isolate::Scope is(iso);
		v8::HandleScope hs(iso);
		v8::Local<v8::Context> ctx;
		if(j.app){
			if(j.resetctx){
				closeJobHandles(j.id);
				g_appctx.erase(j.id);
				j.resetctx = false;
			}
			auto it = g_appctx.find(j.id);
			if(it == g_appctx.end()){
				ctx = makeContext(iso);
				g_appctx.emplace(j.id, v8::Global<v8::Context>(iso, ctx));
			}else
				ctx = it->second.Get(iso);
		}else
			ctx = makeContext(iso);
		v8::Context::Scope cs(ctx);
		v8::TryCatch tryc(iso);
		bool ok = true;

		v8::Local<v8::String> source;
		if(!v8::String::NewFromUtf8(iso, src.c_str(),
		    v8::NewStringType::kNormal).ToLocal(&source))
			ok = false;

		v8::Local<v8::Script> script;
		if(ok){
			v8::Local<v8::String> name = v8::String::NewFromUtf8(
			    iso, ("job-" + std::to_string(j.id) + ".js").c_str(),
			    v8::NewStringType::kNormal).ToLocalChecked();
			v8::ScriptOrigin origin(name);
			if(!v8::Script::Compile(ctx, source, &origin)
			    .ToLocal(&script))
				ok = false;
		}
		if(ok){
			v8::Local<v8::Value> result;
			if(script->Run(ctx).ToLocal(&result)){
				if(!result->IsUndefined()){
					v8::TryCatch vtc(iso);
					v8::String::Utf8Value u(iso, result);
					if(*u != nullptr)
						val = *u;
				}
			}else
				ok = false;
		}
		if(!ok){
			if(iso->IsExecutionTerminating()){
				err = "timeout after " +
				    std::to_string(timeout) + "ms\n";
				iso->CancelTerminateExecution();
			}else if(tryc.HasCaught())
				err = exceptionText(iso, ctx, tryc);
			else
				err = "script failed\n";
		}
		if(ok && err.empty()){
			std::string terr = runTimers(ctx, startNs, timeout);
			if(!terr.empty())
				err = terr;
		}
		clearTasks();
		if(!j.app)
			closeJobHandles(j.id);
		tryc.Reset();
	}

	{
		std::lock_guard<std::mutex> lk(mu);
		finished = true;
	}
	cv.notify_all();
	watchdog.join();
	g_cur = nullptr;

	auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
	    std::chrono::steady_clock::now() - start).count();
	{
		std::lock_guard<std::mutex> lk(j.mu);
		j.err = err;
		j.val = val;
		j.status = (err.empty() ? "ok " : "error ") +
		    std::to_string(ms) + "ms";
		j.mtime = time(nullptr);
	}
}

static void
runOn(const RunReq &req)
{
	Job &j = *req.j;
	std::string src;
	int timeout;

	{
		std::lock_guard<std::mutex> lk(j.mu);
		j.status = "running";
		j.mtime = time(nullptr);
		src = j.src;
		timeout = j.timeout;
	}
	runScript(j, src, timeout);
	{
		std::lock_guard<std::mutex> lk(j.mu);
		j.busy = false;
	}
	if(!req.sync)
		return;
	bool flushed;
	{
		std::lock_guard<std::mutex> lk(g_tagmu);
		flushed = g_flushed.erase(req.tag) != 0;
		g_pending.erase(req.tag);
	}
	if(flushed)
		return;
	Out o;
	o.u32(req.count);
	o.finish(Rwrite, req.tag);
	writeReply(o);
}

/*
 * Make the per-worker directories and id files once, before any worker
 * thread starts.  Concurrent mkdir() of the shared <base>/work raced and
 * the loser's errno was not always EEXIST on 9front.
 */
static bool
workerSetup(int n)
{
	char dir[1024], path[1024], id[32];
	int fd, i, m;

	snprintf(path, sizeof path, "%s/work", g_baseRoot.c_str());
	if(mkdir(path, 0700) < 0 && errno != EEXIST){
		fprintf(stderr, "vp98: mkdir %s: %s\n", path, strerror(errno));
		return false;
	}
	for(i = 0; i <= n; i++){
		snprintf(dir, sizeof dir, "%s/w%d", g_baseRoot.c_str(), i);
		if(mkdir(dir, 0700) < 0 && errno != EEXIST){
			fprintf(stderr, "vp98: mkdir %s: %s\n", dir,
			    strerror(errno));
			return false;
		}
		snprintf(path, sizeof path, "%s/id", dir);
		fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
		if(fd >= 0){
			m = snprintf(id, sizeof id, "%d\n", i);
			write(fd, id, m);
			close(fd);
		}
	}
	return true;
}

/*
 * Give this worker a private namespace rooted at <base>/w<idx>.  Called
 * before the isolate, so the platform threads it creates inherit it.
 */
static bool
workerNamespace(int idx)
{
	char path[1024];

	/*
	 * The worker's world is the -r directory.  Non-ns jobs resolve their
	 * workspace below it; ns jobs see it as /.  The worker's own
	 * directory is mounted at /work so its mounts are distinguishable.
	 */
	if(p9_rfork(RFNAMEG) < 0){
		fprintf(stderr, "vp98: worker %d: rfork: %s\n", idx,
		    strerror(errno));
		return false;
	}
	if(p9_bind(g_baseRoot.c_str(), "/", MREPL | MCREATE) < 0){
		fprintf(stderr, "vp98: worker %d: bind %s: %s\n", idx,
		    g_baseRoot.c_str(), strerror(errno));
		return false;
	}
	snprintf(path, sizeof path, "/w%d", idx);
	if(p9_bind(path, "/work", MREPL | MCREATE) < 0){
		fprintf(stderr, "vp98: worker %d: bind %s: %s\n", idx, path,
		    strerror(errno));
		return false;
	}
	return true;
}

static void
workerMain(int idx)
{
	if(!workerNamespace(idx)){
		std::lock_guard<std::mutex> lk(g_readymu);
		g_failed++;
		g_readycv.notify_all();
		return;
	}
	g_allocator = v8::ArrayBuffer::Allocator::NewDefaultAllocator();
	v8::Isolate::CreateParams params;
	params.array_buffer_allocator = g_allocator;
	g_iso = v8::Isolate::New(params);
	g_ts = new TimerState;
	{
		std::lock_guard<std::mutex> lk(g_readymu);
		if(g_iso == nullptr)
			g_failed++;
		else
			g_ready++;
	}
	g_readycv.notify_all();
	if(g_iso == nullptr)
		return;
	for(;;){
		RunReq req;
		{
			std::unique_lock<std::mutex> lk(g_qmu);
			g_qcv.wait(lk, []{ return !g_queue.empty(); });
			req = g_queue.front();
			g_queue.pop_front();
		}
		runOn(req);
	}
}

static void
appWorkerMain(int idx)
{
	if(!workerNamespace(idx)){
		std::lock_guard<std::mutex> lk(g_readymu);
		g_failed++;
		g_readycv.notify_all();
		return;
	}
	g_allocator = v8::ArrayBuffer::Allocator::NewDefaultAllocator();
	v8::Isolate::CreateParams params;
	params.array_buffer_allocator = g_allocator;
	g_iso = v8::Isolate::New(params);
	g_ts = new TimerState;
	{
		std::lock_guard<std::mutex> lk(g_readymu);
		if(g_iso == nullptr)
			g_failed++;
		else
			g_ready++;
	}
	g_readycv.notify_all();
	if(g_iso == nullptr)
		return;
	for(;;){
		RunReq req;
		{
			std::unique_lock<std::mutex> lk(g_appqmu);
			g_appqcv.wait(lk, []{ return !g_appq.empty(); });
			req = g_appq.front();
			g_appq.pop_front();
		}
		runOn(req);
	}
}

static bool
startWorkers(int n)
{
	if(!workerSetup(n))
		return false;
	for(int i = 0; i < n; i++){
		std::thread t(workerMain, i);
		t.detach();
	}
	{
		std::thread t(appWorkerMain, n);
		t.detach();
	}
	std::unique_lock<std::mutex> lk(g_readymu);
	g_readycv.wait(lk, [&]{ return g_ready + g_failed >= n + 1; });
	return g_failed == 0;
}

static int
ncpu()
{
	int fd, n = 0;
	char buf[512];
	long r;

	fd = p9_open("/dev/sysstat", 0);
	if(fd < 0)
		return 1;
	while((r = p9_read(fd, buf, sizeof buf)) > 0)
		for(long i = 0; i < r; i++)
			if(buf[i] == '\n')
				n++;
	p9_close(fd);
	return n > 0 ? n : 1;
}

static void
enqueueRun(Job *j, uint16_t tag, uint32_t count, bool sync)
{
	if(j->app){
		std::lock_guard<std::mutex> lk(g_appqmu);
		g_appq.push_back(RunReq{j, tag, count, sync});
		g_appqcv.notify_one();
		return;
	}
	{
		std::lock_guard<std::mutex> lk(g_qmu);
		g_queue.push_back(RunReq{j, tag, count, sync});
	}
	g_qcv.notify_one();
}

/* ------------------------------------------------------------------ */
/* 9P server                                                          */

/*
 * 9P authentication.  The server does not implement p9any itself; it
 * proxies the auth fid to the user's factotum exactly as libauth's
 * fauth_proxy() does.  factotum holds the keys (unlocked from secstore
 * at login) and does the p9any/dp9ik/p9sk1 exchange.
 */
struct AuthState {
	int rpc = -1;
	bool started = false;
	bool done = false;
	bool failed = false;
	size_t need = 0;
	std::string in;		/* bytes from the client */
	std::string out;	/* bytes for the client */
	std::string err;
	std::string cuid, suid;

	~AuthState()
	{
		if(rpc >= 0)
			close(rpc);
	}
};

struct Fid {
	uint32_t job = 0;
	int kind = KRoot;
	bool open = false;
	int mode = 0;
	std::string user;
	std::shared_ptr<AuthState> auth;
};

static std::map<uint32_t, Fid> g_fids;
static std::string g_user = "none";
static uint32_t g_msize = kMsize;

enum {
	ARok = 0, ARdone, ARerror, ARneedkey, ARbadkey, ARphase, ARtoosmall,
	ARfail,
};
static const int kAuthRpcMax = 4096;

static int
authRpc(AuthState &a, const char *verb, const void *data, size_t n,
    std::string &arg)
{
	std::string req(verb);
	char buf[kAuthRpcMax + 1];
	ssize_t r;

	req += ' ';
	if(n != 0)
		req.append((const char *)data, n);
	if(req.size() > kAuthRpcMax)
		return ARfail;
	if(write(a.rpc, req.data(), req.size()) != (ssize_t)req.size())
		return ARfail;
	r = read(a.rpc, buf, kAuthRpcMax);
	if(r <= 0)
		return ARfail;
	std::string resp(buf, (size_t)r);
	size_t sp = resp.find(' ');
	std::string v = sp == std::string::npos ? resp : resp.substr(0, sp);

	arg = sp == std::string::npos ? std::string() : resp.substr(sp + 1);
	if(v == "ok") return ARok;
	if(v == "done") return ARdone;
	if(v == "error") return ARerror;
	if(v == "needkey") return ARneedkey;
	if(v == "badkey") return ARbadkey;
	if(v == "phase") return ARphase;
	if(v == "toosmall") return ARtoosmall;
	return ARfail;
}

static bool
authStart(AuthState &a)
{
	static const char spec[] = "proto=p9any role=server";
	std::string arg;

	a.rpc = open("/mnt/factotum/rpc", O_RDWR);
	if(a.rpc < 0){
		a.err = "open /mnt/factotum/rpc: ";
		a.err += strerror(errno);
		a.failed = true;
		return false;
	}
	if(authRpc(a, "start", spec, sizeof spec - 1, arg) != ARok){
		a.err = "factotum start: " + arg;
		a.failed = true;
		return false;
	}
	a.started = true;
	return true;
}

static bool
authInfo(AuthState &a)
{
	std::string arg, cap;

	if(authRpc(a, "authinfo", nullptr, 0, arg) != ARok){
		a.err = "factotum authinfo: " + arg;
		return false;
	}
	size_t i = 0;
	auto gs = [&](std::string &s) -> bool {
		if(i + 2 > arg.size())
			return false;
		unsigned n = (unsigned)(unsigned char)arg[i] |
		    (unsigned)(unsigned char)arg[i + 1] << 8;
		i += 2;
		if(i + n > arg.size())
			return false;
		s.assign(arg, i, n);
		i += n;
		return true;
	};
	if(!gs(a.cuid) || !gs(a.suid) || !gs(cap))
		return false;
	a.done = true;
	return true;
}

static void
authStep(AuthState &a)
{
	if(!a.started || a.done || a.failed)
		return;
	for(;;){
		std::string arg;

		if(a.need > 0){
			if(a.in.size() < a.need)
				return;
			int r = authRpc(a, "write", a.in.data(), a.need, arg);
			if(r == ARok){
				a.in.erase(0, a.need);
				a.need = 0;
				continue;
			}
			if(r == ARtoosmall){
				/* The phase wants a larger total; keep the
				 * bytes we already have and wait for more,
				 * then retry with the whole buffer (this is
				 * fauth_proxy's read-to-m / write(buf, n)
				 * loop). */
				long m = atol(arg.c_str());
				if(m <= (long)a.need || m > kAuthRpcMax){
					a.err = "factotum phase size";
					a.failed = true;
					return;
				}
				a.need = (size_t)m;
				continue;
			}
			a.err = "factotum write: " + arg;
			a.failed = true;
			return;
		}

		int r = authRpc(a, "read", nullptr, 0, arg);
		switch(r){
		case ARok:
			a.out += arg;
			continue;
		case ARdone:
			if(!authInfo(a)){
				a.failed = true;
				if(a.err.empty())
					a.err = "factotum authinfo failed";
			}
			return;
		case ARphase:
			/* Learn the phase size, then wait for that many
			 * bytes from the client (fauth_proxy's write(0)
			 * then write(m) sequence). */
			r = authRpc(a, "write", nullptr, 0, arg);
			if(r == ARtoosmall){
				long m = atol(arg.c_str());
				if(m <= 0 || m > kAuthRpcMax){
					a.err = "factotum phase size";
					a.failed = true;
					return;
				}
				a.need = (size_t)m;
				continue;
			}
			if(r != ARok){
				a.err = "factotum phase: " + arg;
				a.failed = true;
				return;
			}
			continue;
		case ARneedkey:
			a.err = "factotum needs a key: " + arg;
			a.failed = true;
			return;
		case ARbadkey:
			a.err = "factotum rejected the key: " + arg;
			a.failed = true;
			return;
		default:
			a.err = "factotum: " + arg;
			a.failed = true;
			return;
		}
	}
}

static void
putstat(Out &o, const std::string &name, uint64_t path, uint32_t mode,
    uint64_t length, const std::string &uid, time_t mtime)
{
	size_t start = o.b.size();
	uint32_t t = (uint32_t)mtime;

	o.u16(0);			/* size, patched below */
	o.u16(0);			/* type */
	o.u32(0);			/* dev */
	o.u8((mode & DMDIR) ? QTDIR : QTFILE);
	o.u32(0);			/* qid.vers */
	o.u64(path);
	o.u32(mode);
	o.u32(t);
	o.u32(t);
	o.u64(length);
	o.str(name);
	o.str(uid);
	o.str(uid);
	o.str(uid);
	size_t sz = o.b.size() - start - 2;
	o.b[start] = (uint8_t)sz;
	o.b[start + 1] = (uint8_t)(sz >> 8);
}

static std::string
fileContentLocked(Job &j, int kind)
{
	switch(kind){
	case KCtl:   return std::string();
	case KSrc:   return j.src;
	case KOut:   return j.out;
	case KErr:   return j.err;
	case KVal:   return j.val;
	case KStatus: return j.status + "\n";
	}
	return std::string();
}

static std::string
fileContent(Job &j, int kind)
{
	std::lock_guard<std::mutex> lk(j.mu);
	return fileContentLocked(j, kind);
}

static uint32_t
fileMode(int kind)
{
	switch(kind){
	case KRoot:
	case KJobDir:
		return DMDIR | 0700;
	case KCtl:
	case KSrc:
		return 0600;
	case KClone:
		return 0444;
	default:			/* out, err, val, status */
		return 0400;
	}
}

static std::string
dirListing(const Fid &f, const std::string &uid)
{
	Out o;
	time_t now = time(nullptr);

	if(f.kind == KRoot){
		o.b.clear();
		putstat(o, "clone", 2, 0444, 0, uid, now);
		for(auto &kv : g_jobs){
			Job &j = *kv.second;
			if(j.removed)
				continue;
			if(!f.user.empty() && j.owner != f.user)
				continue;
			putstat(o, std::to_string(j.id), dirPath(j.id),
			    fileMode(KJobDir), 0, uid, j.mtime);
		}
		return std::string((const char *)o.b.data(), o.b.size());
	}
	if(f.kind == KJobDir){
		Job *j = jobById(f.job);
		if(j == nullptr)
			return std::string();
		o.b.clear();
		for(int k = KCtl; k <= KStatus; k++){
			std::string body = fileContent(*j, k);
			putstat(o, kFileNames[k], filePath(j->id, k),
			    fileMode(k), body.size(), uid, j->mtime);
		}
		return std::string((const char *)o.b.data(), o.b.size());
	}
	return std::string();
}

static bool
resolveName(const Fid &f, const std::string &name, Fid &nf)
{
	if(f.kind == KRoot){
		if(name == "clone"){
			nf.job = 0;
			nf.kind = KClone;
			return true;
		}
		if(name.empty() || name.size() > 9)
			return false;
		for(char c : name)
			if(c < '0' || c > '9')
				return false;
		uint32_t id = (uint32_t)strtoul(name.c_str(), nullptr, 10);
		Job *j = jobById(id);
		if(j == nullptr)
			return false;
		if(!f.user.empty() && j->owner != f.user)
			return false;
		nf.job = id;
		nf.kind = KJobDir;
		return true;
	}
	if(f.kind == KJobDir){
		for(int k = KCtl; k <= KStatus; k++){
			if(name == kFileNames[k]){
				nf.job = f.job;
				nf.kind = k;
				return true;
			}
		}
	}
	return false;
}

static void
clunkFid(uint32_t fid)
{
	g_fids.erase(fid);
}

static uint8_t
doRead(In &in, Out &out)
{
	uint32_t fid = in.u32();
	uint64_t off = in.u64();
	uint32_t cnt = in.u32();
	auto it = g_fids.find(fid);
	std::string data;

	if(it == g_fids.end() || !in.ok){
		out.str("bad fid");
		return Rerror;
	}
	Fid &f = it->second;
	if(f.kind == KAuth){
		AuthState &a = *f.auth;
		if(a.failed){
			out.str(a.err);
			return Rerror;
		}
		if(a.out.empty()){
			out.u32(0);
			return Rread;
		}
		size_t n = a.out.size() < cnt ? a.out.size() : cnt;
		out.u32((uint32_t)n);
		out.data(a.out.data(), n);
		a.out.erase(0, n);
		return Rread;
	}
	if(!f.open){
		out.str("fid not open");
		return Rerror;
	}
	if(f.kind == KRoot || f.kind == KJobDir){
		data = dirListing(f, f.user.empty() ? g_user : f.user);
	}else if(f.kind == KClone){
		if(off == 0){
			int id = newJob(f.user);
			if(id < 0){
				out.str("too many jobs or cannot create workspace");
				return Rerror;
			}
			data = std::to_string(id) + "\n";
		}
	}else{
		Job *j = jobById(f.job);
		if(j == nullptr || j->removed ||
		    (!f.user.empty() && j->owner != f.user)){
			out.str("no such job");
			return Rerror;
		}
		data = fileContent(*j, f.kind);
	}
	if(off >= data.size())
		data.clear();
	else
		data.erase(0, (size_t)off);
	if(data.size() > cnt)
		data.resize(cnt);
	if(data.size() > g_msize - 11)
		data.resize(g_msize - 11);
	out.u32((uint32_t)data.size());
	out.data(data.data(), data.size());
	return Rread;
}

static uint8_t
doWrite(In &in, Out &out, uint16_t tag)
{
	uint32_t fid = in.u32();
	uint64_t off = in.u64();
	uint32_t cnt = in.u32();
	auto it = g_fids.find(fid);

	if(it == g_fids.end() || !in.ok || in.i + cnt > in.n){
		out.str("bad write");
		return Rerror;
	}
	Fid &f = it->second;
	const char *data = (const char *)in.b + in.i;
	in.i += cnt;

	if(f.kind == KAuth){
		AuthState &a = *f.auth;
		a.in.append(data, cnt);
		authStep(a);
		if(a.failed){
			out.str(a.err);
			return Rerror;
		}
		out.u32(cnt);
		return Rwrite;
	}
	if(!f.open || (f.mode & 3) == 0){
		out.str("fid not open for writing");
		return Rerror;
	}
	{
		Job *oj = jobById(f.job);
		if(oj != nullptr && !f.user.empty() && oj->owner != f.user){
			out.str("permission denied");
			return Rerror;
		}
	}

	if(f.kind == KCtl){
		if(off != 0){
			out.str("ctl takes one write");
			return Rerror;
		}
		Job *j = jobById(f.job);
		if(j == nullptr || j->removed){
			out.str("no such job");
			return Rerror;
		}
		std::string cmd(data, cnt);
		while(!cmd.empty() && (cmd.back() == '\n' || cmd.back() == ' '))
			cmd.pop_back();
		if(cmd == "run" || cmd == "start"){
			bool sync = cmd == "run";
			{
				std::lock_guard<std::mutex> lk(j->mu);
				if(j->busy){
					out.str("job is already queued or running");
					return Rerror;
				}
				j->busy = true;
				j->status = "queued";
				j->out.clear();
				j->err.clear();
				j->val.clear();
				j->outTruncated = false;
				j->mtime = time(nullptr);
			}
			if(sync){
				std::lock_guard<std::mutex> lk(g_tagmu);
				g_pending.insert(tag);
			}
			enqueueRun(j, sync ? tag : 0, cnt, sync);
			if(sync)
				return RPending;
			out.u32(cnt);
			return Rwrite;
		}else if(cmd == "ns" || cmd == "workspace"){
			std::lock_guard<std::mutex> lk(j->mu);
			if(j->busy){
				out.str("job is already queued or running");
				return Rerror;
			}
			j->ns = cmd == "ns";
		}else if(cmd == "app"){
			std::lock_guard<std::mutex> lk(j->mu);
			if(j->busy){
				out.str("job is already queued or running");
				return Rerror;
			}
			j->app = true;
		}else if(cmd == "reset"){
			std::lock_guard<std::mutex> lk(j->mu);
			if(j->busy){
				out.str("job is already queued or running");
				return Rerror;
			}
			j->src.clear();
			j->out.clear();
			j->err.clear();
			j->val.clear();
			j->status = "idle";
			j->outTruncated = false;
			if(j->app)
				j->resetctx = true;
			j->mtime = time(nullptr);
		}else if(cmd == "remove"){
			{
				std::lock_guard<std::mutex> lk(j->mu);
				if(j->busy){
					out.str("job is already queued or running");
					return Rerror;
				}
				j->removed = true;
			}
			closeJobHandles(j->id);
			rmtree(j->root);
			g_jobs.erase(j->id);
		}else if(cmd.compare(0, 8, "timeout ") == 0){
			long ms = strtol(cmd.c_str() + 8, nullptr, 10);
			if(ms < 50)
				ms = 50;
			if(ms > 60000)
				ms = 60000;
			std::lock_guard<std::mutex> lk(j->mu);
			j->timeout = (int)ms;
		}else{
			out.str("unknown command");
			return Rerror;
		}
	}else if(f.kind == KSrc){
		Job *j = jobById(f.job);
		if(j == nullptr || j->removed){
			out.str("no such job");
			return Rerror;
		}
		std::lock_guard<std::mutex> lk(j->mu);
		if(off != j->src.size()){
			out.str("src must be written sequentially");
			return Rerror;
		}
		if(j->src.size() + cnt > kMaxSrc){
			out.str("script too large");
			return Rerror;
		}
		j->src.append(data, cnt);
		j->mtime = time(nullptr);
	}else if(f.kind == KOut || f.kind == KErr || f.kind == KVal){
		Job *j = jobById(f.job);
		if(j == nullptr || j->removed){
			out.str("no such job");
			return Rerror;
		}
		std::lock_guard<std::mutex> lk(j->mu);
		std::string *dst = f.kind == KOut ? &j->out :
		    f.kind == KErr ? &j->err : &j->val;
		if(off == 0)
			dst->clear();
		if(off != dst->size()){
			out.str("not sequential");
			return Rerror;
		}
		if(dst->size() + cnt > kMaxOut){
			out.str("buffer full");
			return Rerror;
		}
		dst->append(data, cnt);
	}else{
		out.str("file is not writable");
		return Rerror;
	}
	out.u32(cnt);
	return Rwrite;
}

static uint8_t
dispatch(uint8_t type, In &in, Out &out, uint16_t tag)
{
	switch(type){
	case Tversion: {
		uint32_t msize = in.u32();
		std::string version = in.str();
		if(!in.ok){
			out.str("bad version");
			return Rerror;
		}
		g_fids.clear();
		if(msize < 256)
			msize = 256;
		if(msize > kMsize)
			msize = kMsize;
		g_msize = msize;
		out.u32(msize);
		out.str("9P2000");
		return Rversion;
	}
	case Tauth: {
		uint32_t afid = in.u32();
		std::string uname = in.str();
		std::string aname = in.str();
		(void)aname;
		if(!in.ok){
			out.str("bad auth");
			return Rerror;
		}
		auto st = std::make_shared<AuthState>();
		if(!authStart(*st)){
			out.str(st->err);
			return Rerror;
		}
		/* The 9p client's first move is a read: p9any's server side
		 * must offer proto@domain.  Run the proxy up to the point
		 * where it waits for the client's choice. */
		authStep(*st);
		if(st->failed){
			out.str(st->err);
			return Rerror;
		}
		Fid f;
		f.kind = KAuth;
		f.auth = st;
		f.user = uname;
		g_fids[afid] = f;
		out.u8(QTFILE);
		out.u32(0);
		out.u64(0x8000 + afid);
		return Rauth;
	}
	case Tattach: {
		uint32_t fid = in.u32();
		uint32_t afid = in.u32();
		std::string uname = in.str();
		std::string aname = in.str();
		bool authed = false;
		std::string authuser;
		(void)aname;

		if(!in.ok){
			out.str("bad attach");
			return Rerror;
		}
		if(afid != 0xffffffffu){
			auto ait = g_fids.find(afid);
			if(ait == g_fids.end() || ait->second.kind != KAuth){
				out.str("bad auth fid");
				return Rerror;
			}
			authStep(*ait->second.auth);
			if(ait->second.auth->failed){
				out.str(ait->second.auth->err);
				return Rerror;
			}
			if(ait->second.auth->done){
				authed = true;
				authuser = ait->second.auth->suid;
			}else if(g_authRequired){
				out.str(ait->second.auth->err.empty() ?
				    "authentication incomplete" :
				    ait->second.auth->err);
				return Rerror;
			}
			/* Optional auth: a failed exchange falls back to the
			 * uname, matching mount(1)'s behaviour of proceeding
			 * with the afid after auth_proxy fails. */
		}
		if(g_authRequired && !authed){
			out.str("authentication required");
			return Rerror;
		}
		if(!g_serverUser.empty() && uname != g_serverUser){
			out.str("permission denied: this server serves " +
			    g_serverUser);
			return Rerror;
		}
		if(authed){
			if(!g_serverUser.empty() && authuser != g_serverUser){
				out.str("permission denied: authenticated as " +
				    authuser);
				return Rerror;
			}
			uname = authuser;
			fprintf(stderr, "vp98: authenticated %s\n",
			    authuser.c_str());
		}
		if(!uname.empty())
			g_user = uname;
		Fid f;
		f.kind = KRoot;
		f.user = uname;
		g_fids[fid] = f;
		out.u8(QTDIR);
		out.u32(0);
		out.u64(1);
		return Rattach;
	}
	case Tflush:
		return Rflush;
	case Twalk: {
		uint32_t fid = in.u32();
		uint32_t newfid = in.u32();
		uint16_t nwname = in.u16();
		std::vector<std::string> names;
		for(int i = 0; i < nwname && in.ok; i++)
			names.push_back(in.str());
		auto it = g_fids.find(fid);
		if(it == g_fids.end() || !in.ok || names.size() != nwname){
			out.str("bad walk");
			return Rerror;
		}
		Fid cur = it->second;
		std::vector<uint64_t> qids;
		std::vector<uint8_t> types;
		for(const std::string &nm : names){
			Fid nf;
			if(!resolveName(cur, nm, nf))
				break;
			cur.job = nf.job;
			cur.kind = nf.kind;
			if(nf.kind == KRoot)
				qids.push_back(1);
			else if(nf.kind == KClone)
				qids.push_back(2);
			else if(nf.kind == KJobDir)
				qids.push_back(dirPath(nf.job));
			else
				qids.push_back(filePath(nf.job, nf.kind));
			types.push_back(nf.kind == KRoot || nf.kind == KJobDir ?
			    QTDIR : QTFILE);
		}
		if(names.size() > 0 && qids.empty()){
			out.str("file does not exist");
			return Rerror;
		}
		g_fids[newfid] = cur;
		out.u16((uint16_t)qids.size());
		for(size_t i = 0; i < qids.size(); i++){
			out.u8(types[i]);
			out.u32(0);
			out.u64(qids[i]);
		}
		return Rwalk;
	}
	case Topen: {
		uint32_t fid = in.u32();
		uint8_t mode = in.u8();
		auto it = g_fids.find(fid);
		if(it == g_fids.end() || !in.ok){
			out.str("bad fid");
			return Rerror;
		}
		Fid &f = it->second;
		uint32_t perm = fileMode(f.kind);
		Job *j = jobById(f.job);

		if(j != nullptr && !f.user.empty() && j->owner != f.user){
			out.str("permission denied");
			return Rerror;
		}
		if((f.kind == KRoot || f.kind == KJobDir) &&
		    (mode & 3) != 0){
			out.str("directories are read-only");
			return Rerror;
		}
		if((mode & 3) == 1 && (perm & 0200) == 0){
			out.str("permission denied");
			return Rerror;
		}
		if((mode & 3) == 2 &&
		    ((perm & 0200) == 0 || (perm & 0400) == 0)){
			out.str("permission denied");
			return Rerror;
		}
		if(mode & P9OTRUNC){
			if(j != nullptr){
				switch(f.kind){
				case KSrc: j->src.clear(); break;
				case KOut: j->out.clear(); break;
				case KErr: j->err.clear(); break;
				case KVal: j->val.clear(); break;
				}
			}
		}
		f.open = true;
		f.mode = mode;
		if(f.kind == KRoot)
			out.u8(QTDIR), out.u32(0), out.u64(1);
		else if(f.kind == KClone)
			out.u8(QTFILE), out.u32(0), out.u64(2);
		else if(f.kind == KJobDir)
			out.u8(QTDIR), out.u32(0), out.u64(dirPath(f.job));
		else
			out.u8(QTFILE), out.u32(0), out.u64(filePath(f.job, f.kind));
		out.u32(0);
		return Ropen;
	}
	case Tcreate: {
		uint32_t fid = in.u32();
		std::string name = in.str();
		uint32_t perm = in.u32();
		uint8_t mode = in.u8();
		auto it = g_fids.find(fid);

		if(it == g_fids.end() || !in.ok){
			out.str("bad create");
			return Rerror;
		}
		Fid &f = it->second;
		if(f.kind == KJobDir){
			Job *j = jobById(f.job);
			for(int k = KCtl; k <= KStatus; k++){
				if(name != kFileNames[k])
					continue;
				if(j == nullptr || j->removed){
					out.str("no such job");
					return Rerror;
				}
				if(!f.user.empty() && j->owner != f.user){
					out.str("permission denied");
					return Rerror;
				}
				if(((fileMode(k) & 0200) == 0) &&
				    ((mode & 3) == 1 || (mode & 3) == 2)){
					out.str("permission denied");
					return Rerror;
				}
				switch(k){
				case KSrc: j->src.clear(); break;
				case KOut: j->out.clear(); break;
				case KErr: j->err.clear(); break;
				case KVal: j->val.clear(); break;
				}
				f.kind = k;
				f.open = true;
				f.mode = mode;
				out.u8(QTFILE);
				out.u32(0);
				out.u64(filePath(f.job, k));
				out.u32(0);
				(void)perm;
				return Rcreate;
			}
		}
		out.str("create not supported; use clone");
		return Rerror;
	}
	case Tread:
		return doRead(in, out);
	case Twrite:
		return doWrite(in, out, tag);
	case Tclunk: {
		uint32_t fid = in.u32();
		if(!in.ok){
			out.str("bad clunk");
			return Rerror;
		}
		clunkFid(fid);
		return Rclunk;
	}
	case Tremove: {
		uint32_t fid = in.u32();
		auto it = g_fids.find(fid);
		if(it == g_fids.end() || !in.ok){
			out.str("bad fid");
			return Rerror;
		}
		if(it->second.kind != KJobDir){
			out.str("can only remove a job directory");
			return Rerror;
		}
		Job *j = jobById(it->second.job);
		if(j == nullptr){
			out.str("no such job");
			return Rerror;
		}
		if(!it->second.user.empty() && j->owner != it->second.user){
			out.str("permission denied");
			return Rerror;
		}
		{
			std::lock_guard<std::mutex> lk(j->mu);
			if(j->busy){
				out.str("job is already queued or running");
				return Rerror;
			}
			j->removed = true;
		}
		closeJobHandles(j->id);
		rmtree(j->root);
		g_jobs.erase(j->id);
		clunkFid(fid);
		return Rremove;
	}
	case Tstat: {
		uint32_t fid = in.u32();
		auto it = g_fids.find(fid);
		if(it == g_fids.end() || !in.ok){
			out.str("bad fid");
			return Rerror;
		}
		Fid &f = it->second;
		std::string uid = f.user.empty() ? g_user : f.user;
		Out st;
		st.b.clear();		/* no reply header in the stat bytes */
		if(f.kind == KRoot){
			putstat(st, "/", 1, fileMode(KRoot), 0, uid, time(nullptr));
		}else if(f.kind == KClone){
			putstat(st, "clone", 2, fileMode(KClone), 0, uid,
			    time(nullptr));
		}else if(f.kind == KJobDir){
			Job *j = jobById(f.job);
			if(j == nullptr){
				out.str("no such job");
				return Rerror;
			}
			putstat(st, std::to_string(j->id), dirPath(j->id),
			    fileMode(KJobDir), 0, uid, j->mtime);
		}else{
			Job *j = jobById(f.job);
			if(j == nullptr){
				out.str("no such job");
				return Rerror;
			}
			putstat(st, kFileNames[f.kind], filePath(f.job, f.kind),
			    fileMode(f.kind), fileContent(*j, f.kind).size(),
			    uid, j->mtime);
		}
		out.u16((uint16_t)st.b.size());
		out.data(st.b.data(), st.b.size());
		return Rstat;
	}
	case Twstat:
		out.str("wstat not supported");
		return Rerror;
	default:
		out.str("unknown message");
		return Rerror;
	}
}

static void
serve(int fd)
{
	g_servefd = fd;
	for(;;){
		uint8_t hdr[4];
		if(!p9readn(fd, hdr, 4))
			break;
		uint32_t sz = (uint32_t)hdr[0] | (uint32_t)hdr[1] << 8 |
		    (uint32_t)hdr[2] << 16 | (uint32_t)hdr[3] << 24;
		if(sz < 7 || sz > (1u << 20))
			break;
		std::vector<uint8_t> msg(sz);
		memcpy(msg.data(), hdr, 4);
		if(!p9readn(fd, msg.data() + 4, sz - 4))
			break;

		In in{msg.data(), sz, 7, true};
		uint8_t type = msg[4];
		uint16_t tag = (uint16_t)msg[5] | (uint16_t)msg[6] << 8;

		if(type == Tflush){
			uint16_t old = in.u16();
			if(in.ok){
				std::lock_guard<std::mutex> lk(g_tagmu);
				if(g_pending.count(old))
					g_flushed.insert(old);
			}
			Out out;
			out.finish(Rflush, old);
			if(!writeReply(out))
				break;
			continue;
		}

		Out out;
		uint8_t rtype = dispatch(type, in, out, tag);
		if(rtype == RPending)
			continue;
		out.finish(rtype, tag);
		if(!writeReply(out))
			break;
	}
}

/* ------------------------------------------------------------------ */
/* Publishing at /srv                                                 */

static int
publish(const std::string &name, int *servefd)
{
	int p[2];
	std::string path = "/srv/" + name;
	char buf[32];
	int n, f;

	if(p9_pipe(p) < 0){
		fprintf(stderr, "vp98: pipe: %s\n", p9errstr().c_str());
		return -1;
	}
	p9_remove(path.c_str());
	f = p9_create(path.c_str(), P9OWRITE, 0600);
	if(f < 0){
		fprintf(stderr, "vp98: create %s: %s\n", path.c_str(),
		    p9errstr().c_str());
		p9_close(p[0]);
		p9_close(p[1]);
		return -1;
	}
	n = snprintf(buf, sizeof buf, "%d", p[0]);
	if(p9_write(f, buf, n) != n){
		fprintf(stderr, "vp98: write %s: %s\n", path.c_str(),
		    p9errstr().c_str());
		p9_close(f);
		p9_close(p[0]);
		p9_close(p[1]);
		return -1;
	}
	p9_close(p[0]);
	*servefd = p[1];
	fprintf(stderr, "vp98: posted %s\n", path.c_str());
	return f;
}

static void
usage()
{
	fprintf(stderr,
	    "usage: vp98 [-a] [-s srvname] [-t timeoutms] [-r root] "
	    "[-u user] [-j workers] [-M srvname:path]... "
	    "[-B srvname:path]...\n");
	exit(1);
}

struct ServiceMount {
	std::string srv;
	std::string path;
};

/*
 * Bind a posted pipe (or other file) into the world.  This is the
 * mini-devdraw channel: one bidirectional pipe carries instructions to
 * the browser and events back, with the pipe queue as backpressure.
 * The binding keeps its own descriptor so the pipe does not hang up
 * between the page's per-call opens.
 */
static bool
bindServices(const std::vector<ServiceMount> &svcs)
{
	size_t i, n;
	int fd;

	for(const auto &m : svcs){
		std::string target = g_baseRoot + "/" + m.path;
		n = target.size();
		for(i = 1; i < n; i++)
			if(target[i] == '/')
				mkdir(target.substr(0, i).c_str(), 0700);
		p9_create(target.c_str(), 1, 0666);
		fd = p9_open(("/srv/" + m.srv).c_str(), 2);
		if(fd < 0){
			fprintf(stderr, "vp98: open /srv/%s: %s\n",
			    m.srv.c_str(), p9errstr().c_str());
			return false;
		}
		if(p9_bind(("/srv/" + m.srv).c_str(), target.c_str(),
		    MREPL) < 0){
			fprintf(stderr, "vp98: bind /srv/%s at %s: %s\n",
			    m.srv.c_str(), target.c_str(), p9errstr().c_str());
			p9_close(fd);
			return false;
		}
		/* fd is deliberately kept: it holds the pipe open */
		fprintf(stderr, "vp98: bound /srv/%s at /%s\n", m.srv.c_str(),
		    m.path.c_str());
	}
	return true;
}

/*
 * Mount a posted /srv service into the world before the workers start.
 * The workers chroot to -r, so the service appears at <path> inside every
 * job's namespace.  This is how a page gets its DOM, draw or network
 * servers: the browser posts them and passes -M.
 */
static bool
mountServices(const std::vector<ServiceMount> &svcs)
{
	char path[1024];
	size_t i, n;
	int fd;

	for(const auto &m : svcs){
		std::string target = g_baseRoot + "/" + m.path;
		n = target.size();
		for(i = 1; i < n; i++)
			if(target[i] == '/')
				mkdir(target.substr(0, i).c_str(), 0700);
		mkdir(target.c_str(), 0700);

		std::string srv = "/srv/" + m.srv;
		fd = p9_open(srv.c_str(), 2);
		if(fd < 0){
			fprintf(stderr, "vp98: open %s: %s\n", srv.c_str(),
			    p9errstr().c_str());
			return false;
		}
		snprintf(path, sizeof path, "%s", target.c_str());
		if(p9_mount(fd, -1, path, MREPL | MCREATE, "") < 0){
			fprintf(stderr, "vp98: mount %s at %s: %s\n",
			    srv.c_str(), path, p9errstr().c_str());
			p9_close(fd);
			return false;
		}
		p9_close(fd);
		fprintf(stderr, "vp98: mounted %s at /%s\n", srv.c_str(),
		    m.path.c_str());
	}
	return true;
}

int
main(int argc, char **argv)
{
	std::string srvname = "vp98";
	std::string base = g_baseRoot;
	std::string user;
	int timeout = 5000;
	int servefd;
	int nworkers = 0;
	std::vector<ServiceMount> services;
	std::vector<ServiceMount> binds;

	for(int i = 1; i < argc; i++){
		std::string a = argv[i];
		if(a == "-s" && i + 1 < argc)
			srvname = argv[++i];
		else if(a == "-t" && i + 1 < argc)
			timeout = atoi(argv[++i]);
		else if(a == "-r" && i + 1 < argc)
			base = argv[++i];
		else if(a == "-u" && i + 1 < argc)
			user = argv[++i];
		else if(a == "-j" && i + 1 < argc)
			nworkers = atoi(argv[++i]);
		else if(a == "-M" && i + 1 < argc){
			std::string spec = argv[++i];
			size_t c = spec.find(':');
			if(c == std::string::npos || c == 0 ||
			   c + 1 == spec.size())
				usage();
			services.push_back(
			    {spec.substr(0, c), spec.substr(c + 1)});
		}else if(a == "-B" && i + 1 < argc){
			std::string spec = argv[++i];
			size_t c = spec.find(':');
			if(c == std::string::npos || c == 0 ||
			   c + 1 == spec.size())
				usage();
			binds.push_back(
			    {spec.substr(0, c), spec.substr(c + 1)});
		}else if(a == "-a")
			g_authRequired = true;
		else
			usage();
	}
	if(timeout < 50)
		timeout = 50;
	if(timeout > 60000)
		timeout = 60000;
	g_defaultTimeout = timeout;
	g_baseRoot = base;
	g_serverUser = user.empty() ? currentUser() : user;
	if(!ensureDir(g_baseRoot)){
		fprintf(stderr, "vp98: cannot create %s: %s\n",
		    g_baseRoot.c_str(), strerror(errno));
		return 1;
	}
	if(!mountServices(services))
		return 1;
	if(!bindServices(binds))
		return 1;

	if(nworkers <= 0){
		nworkers = ncpu();
		if(nworkers > 4)
			nworkers = 4;
	}
	if(!v8init())
		return 1;
	if(!startWorkers(nworkers)){
		fprintf(stderr, "vp98: cannot create worker isolates\n");
		return 1;
	}
	if(publish(srvname, &servefd) < 0)
		return 1;

	serve(servefd);
	_exits(nullptr);
}
