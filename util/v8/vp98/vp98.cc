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
 *   /<id>/ctl              write: "run", "reset", "remove", "timeout <ms>"
 *   /<id>/src              read/write: the script
 *   /<id>/out              read: print() output of the last run
 *   /<id>/err              read: exception or timeout text
 *   /<id>/val              read: completion value, ToString()
 *   /<id>/status           read: "idle" | "running" | "ok <ms>ms" | "error <ms>ms"
 *
 * A run compiles and executes <id>/src in a fresh context.  It is
 * synchronous: the Rwrite for "run" comes back when the script is done.
 * A watchdog thread terminates the isolate after the job's timeout, so a
 * runaway script cannot wedge the server.
 */
#include <v8.h>
#include <libplatform/libplatform.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" long plan9syscall6(long, ...);

/* ------------------------------------------------------------------ */
/* Plan 9 (9front/amd64) syscalls used directly                       */

enum {
	SysClose  = 4,
	SysOpen   = 14,
	SysRead   = 15,
	SysWrite  = 20,
	SysPipe   = 21,
	SysCreate = 22,
	SysRemove = 25,
	SysErrstr = 41,
};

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
		long r = plan9syscall6(SysRead, fd, (long)p, (long)n, 0, 0, 0);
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
		long r = plan9syscall6(SysWrite, fd, (long)p, (long)n, 0, 0, 0);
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
	plan9syscall6(SysErrstr, (long)buf, sizeof buf - 1, 0, 0, 0, 0);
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
static const size_t kMaxJobs = 16;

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
};

static const char *kFileNames[] = {
	nullptr, nullptr, nullptr, "ctl", "src", "out", "err", "val", "status",
};

struct Job {
	uint32_t id = 0;
	std::string src, out, err, val;
	std::string status = "idle";
	int timeout = 5000;
	bool removed = false;
	bool outTruncated = false;
	time_t mtime = 0;
};

static std::map<uint32_t, std::unique_ptr<Job>> g_jobs;
static uint32_t g_nextJob = 1;
static int g_defaultTimeout = 5000;

static Job *
jobById(uint32_t id)
{
	auto it = g_jobs.find(id);
	return it == g_jobs.end() ? nullptr : it->second.get();
}

static int
newJob()
{
	if(g_jobs.size() >= kMaxJobs)
		return -1;
	uint32_t id = g_nextJob++;
	g_jobs[id] = std::make_unique<Job>();
	g_jobs[id]->id = id;
	g_jobs[id]->timeout = g_defaultTimeout;
	g_jobs[id]->mtime = time(nullptr);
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
static v8::Isolate *g_iso;
static v8::ArrayBuffer::Allocator *g_allocator;
static Job *g_cur;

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
	global->Set(iso, "print", v8::FunctionTemplate::New(iso, printCallback));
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
v8setup()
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
	g_allocator = v8::ArrayBuffer::Allocator::NewDefaultAllocator();
	v8::Isolate::CreateParams params;
	params.array_buffer_allocator = g_allocator;
	g_iso = v8::Isolate::New(params);
	if(g_iso == nullptr){
		fprintf(stderr, "vp98: cannot create isolate\n");
		return false;
	}
	return true;
}

static void
runJob(Job &j)
{
	auto start = std::chrono::steady_clock::now();
	bool timedout = false;

	j.out.clear();
	j.err.clear();
	j.val.clear();
	j.outTruncated = false;
	j.status = "running";
	g_cur = &j;

	std::mutex mu;
	std::condition_variable cv;
	bool finished = false;
	int timeout = j.timeout;

	std::thread watchdog([&] {
		std::unique_lock<std::mutex> lk(mu);
		if(!cv.wait_for(lk, std::chrono::milliseconds(timeout),
		    [&] { return finished; }))
			g_iso->TerminateExecution();
	});

	{
		v8::Isolate::Scope is(g_iso);
		v8::HandleScope hs(g_iso);
		v8::Local<v8::Context> ctx = makeContext(g_iso);
		v8::Context::Scope cs(ctx);
		v8::TryCatch tryc(g_iso);
		bool ok = true;

		v8::Local<v8::String> source;
		if(!v8::String::NewFromUtf8(g_iso, j.src.c_str(),
		    v8::NewStringType::kNormal).ToLocal(&source))
			ok = false;

		v8::Local<v8::Script> script;
		if(ok){
			v8::Local<v8::String> name = v8::String::NewFromUtf8(
			    g_iso, ("job-" + std::to_string(j.id) + ".js").c_str(),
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
					v8::TryCatch vtc(g_iso);
					v8::String::Utf8Value u(g_iso, result);
					if(*u != nullptr)
						j.val = *u;
				}
			}else
				ok = false;
		}
		if(!ok){
			if(g_iso->IsExecutionTerminating()){
				timedout = true;
				j.err = "timeout after " +
				    std::to_string(timeout) + "ms\n";
				g_iso->CancelTerminateExecution();
			}else if(tryc.HasCaught())
				j.err = exceptionText(g_iso, ctx, tryc);
			else
				j.err = "script failed\n";
		}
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
	j.status = (j.err.empty() ? "ok " : "error ") + std::to_string(ms) + "ms";
	j.mtime = time(nullptr);
	(void)timedout;
}

/* ------------------------------------------------------------------ */
/* 9P server                                                          */

struct Fid {
	uint32_t job = 0;
	int kind = KRoot;
	bool open = false;
	int mode = 0;
};

static std::map<uint32_t, Fid> g_fids;
static std::string g_user = "none";
static uint32_t g_msize = kMsize;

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
fileContent(Job &j, int kind)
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
			putstat(o, std::to_string(j.id), dirPath(j.id),
			    DMDIR | 0755, 0, uid, j.mtime);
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
			putstat(o, kFileNames[k], filePath(j->id, k), 0666,
			    body.size(), uid, j->mtime);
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
		if(jobById(id) == nullptr)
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
	if(f.kind == KRoot || f.kind == KJobDir){
		data = dirListing(f, g_user);
	}else if(f.kind == KClone){
		if(off == 0){
			int id = newJob();
			if(id < 0){
				out.str("too many jobs");
				return Rerror;
			}
			data = std::to_string(id) + "\n";
		}
	}else{
		Job *j = jobById(f.job);
		if(j == nullptr || j->removed){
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
doWrite(In &in, Out &out)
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
		if(cmd == "run"){
			runJob(*j);
		}else if(cmd == "reset"){
			j->src.clear();
			j->out.clear();
			j->err.clear();
			j->val.clear();
			j->status = "idle";
			j->outTruncated = false;
			j->mtime = time(nullptr);
		}else if(cmd == "remove"){
			j->removed = true;
			g_jobs.erase(j->id);
		}else if(cmd.compare(0, 8, "timeout ") == 0){
			long ms = strtol(cmd.c_str() + 8, nullptr, 10);
			if(ms < 50)
				ms = 50;
			if(ms > 60000)
				ms = 60000;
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
dispatch(uint8_t type, In &in, Out &out)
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
	case Tauth:
		out.str("authentication not required");
		return Rerror;
	case Tattach: {
		uint32_t fid = in.u32();
		uint32_t afid = in.u32();
		std::string uname = in.str();
		std::string aname = in.str();
		(void)afid; (void)aname;
		if(!in.ok){
			out.str("bad attach");
			return Rerror;
		}
		if(!uname.empty())
			g_user = uname;
		Fid f;
		f.kind = KRoot;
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
		if(newfid != fid && g_fids.count(newfid) != 0){
			out.str("fid already in use");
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
		if((f.kind == KRoot || f.kind == KJobDir) &&
		    (mode & 3) != 0){
			out.str("directories are read-only");
			return Rerror;
		}
		if(mode & P9OTRUNC){
			Job *j = jobById(f.job);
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
	case Tcreate:
		out.str("create not supported; use clone");
		return Rerror;
	case Tread:
		return doRead(in, out);
	case Twrite:
		return doWrite(in, out);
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
		j->removed = true;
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
		Out st;
		st.b.clear();		/* no reply header in the stat bytes */
		if(f.kind == KRoot){
			putstat(st, "/", 1, DMDIR | 0555, 0, g_user, time(nullptr));
		}else if(f.kind == KClone){
			putstat(st, "clone", 2, 0444, 0, g_user, time(nullptr));
		}else if(f.kind == KJobDir){
			Job *j = jobById(f.job);
			if(j == nullptr){
				out.str("no such job");
				return Rerror;
			}
			putstat(st, std::to_string(j->id), dirPath(j->id),
			    DMDIR | 0755, 0, g_user, j->mtime);
		}else{
			Job *j = jobById(f.job);
			if(j == nullptr){
				out.str("no such job");
				return Rerror;
			}
			putstat(st, kFileNames[f.kind], filePath(f.job, f.kind),
			    0666, fileContent(*j, f.kind).size(), g_user, j->mtime);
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
		Out out;
		uint8_t rtype = dispatch(type, in, out);
		out.finish(rtype, tag);
		if(!p9writen(fd, out.b.data(), out.b.size()))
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

	if(plan9syscall6(SysPipe, (long)p, 0, 0, 0, 0, 0) < 0){
		fprintf(stderr, "vp98: pipe: %s\n", p9errstr().c_str());
		return -1;
	}
	plan9syscall6(SysRemove, (long)path.c_str(), 0, 0, 0, 0, 0);
	f = (int)plan9syscall6(SysCreate, (long)path.c_str(), P9OWRITE,
	    0666, 0, 0, 0);
	if(f < 0){
		fprintf(stderr, "vp98: create %s: %s\n", path.c_str(),
		    p9errstr().c_str());
		plan9syscall6(SysClose, p[0], 0, 0, 0, 0, 0);
		plan9syscall6(SysClose, p[1], 0, 0, 0, 0, 0);
		return -1;
	}
	n = snprintf(buf, sizeof buf, "%d", p[0]);
	if(plan9syscall6(SysWrite, f, (long)buf, n, 0, 0, 0) != n){
		fprintf(stderr, "vp98: write %s: %s\n", path.c_str(),
		    p9errstr().c_str());
		plan9syscall6(SysClose, f, 0, 0, 0, 0, 0);
		plan9syscall6(SysClose, p[0], 0, 0, 0, 0, 0);
		plan9syscall6(SysClose, p[1], 0, 0, 0, 0, 0);
		return -1;
	}
	plan9syscall6(SysClose, p[0], 0, 0, 0, 0, 0);
	*servefd = p[1];
	fprintf(stderr, "vp98: posted %s\n", path.c_str());
	return f;
}

static void
usage()
{
	fprintf(stderr, "usage: vp98 [-s srvname] [-t timeoutms]\n");
	exit(1);
}

int
main(int argc, char **argv)
{
	std::string srvname = "vp98";
	int timeout = 5000;
	int servefd;

	for(int i = 1; i < argc; i++){
		std::string a = argv[i];
		if(a == "-s" && i + 1 < argc)
			srvname = argv[++i];
		else if(a == "-t" && i + 1 < argc)
			timeout = atoi(argv[++i]);
		else
			usage();
	}
	if(timeout < 50)
		timeout = 50;
	if(timeout > 60000)
		timeout = 60000;
	g_defaultTimeout = timeout;

	if(!v8setup())
		return 1;
	if(publish(srvname, &servefd) < 0)
		return 1;

	serve(servefd);
	return 0;
}
