/*
 * hclient - drive a vp98 server from inside a Harvey guest.
 *
 * Used as a 9vm boot override: it starts the server image from the host
 * tree, mounts its /srv pipe and exercises it the way test.rc does on
 * 9front (a sequential job, an exception, and two pooled jobs).  It
 * exists because the guest init has no shell.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

extern int mount(int, int, char *, int, char *, int);
extern int fork(void);
extern int exec(char *, char **);
extern void _exits(char *);

enum {
	MREPL = 0,
	OREAD = 0,
	OWRITE = 1,
};

static int failures;

static int
readfile(const char *path, char *buf, int n)
{
	int fd, r;

	fd = open(path, OREAD);
	if(fd < 0)
		return -1;
	r = read(fd, buf, n - 1);
	close(fd);
	if(r < 0)
		return -1;
	buf[r] = 0;
	return r;
}

static int
writefile(const char *path, const char *s)
{
	int fd, n, r;

	n = strlen(s);
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if(fd < 0){
		fprintf(stderr, "hclient: open %s: %s\n", path, strerror(errno));
		return -1;
	}
	r = write(fd, s, n);
	close(fd);
	if(r != n){
		fprintf(stderr, "hclient: write %s: %s\n", path, strerror(errno));
		return -1;
	}
	return 0;
}

static int
clone(char *id, int n)
{
	if(readfile("/mnt/clone", id, n) <= 0){
		fprintf(stderr, "hclient: clone: %s\n", strerror(errno));
		return -1;
	}
	while(id[0] && (id[strlen(id) - 1] == '\n' || id[strlen(id) - 1] == ' '))
		id[strlen(id) - 1] = 0;
	return 0;
}

static void
check(const char *label, const char *got, const char *want)
{
	char *p;

	/* print() adds a newline; compare the record without trailing blanks. */
	p = (char *)got + strlen(got);
	while(p > got && (p[-1] == '\n' || p[-1] == '\r' || p[-1] == ' '))
		p--;
	*p = 0;
	if(strcmp(got, want) == 0)
		fprintf(stderr, "ok    %s\n", label);
	else{
		fprintf(stderr, "FAIL  %s: got [%s]\n", label, got);
		failures++;
	}
}

/* Run one job synchronously and compare one of its files. */
static void
runjob(const char *label, const char *src, const char *file, const char *want)
{
	char id[32], path[64], buf[256];

	if(clone(id, sizeof id) < 0){
		failures++;
		return;
	}
	snprintf(path, sizeof path, "/mnt/%s/src", id);
	if(writefile(path, src) < 0){
		failures++;
		return;
	}
	snprintf(path, sizeof path, "/mnt/%s/ctl", id);
	if(writefile(path, "run") < 0){
		failures++;
		return;
	}
	snprintf(path, sizeof path, "/mnt/%s/%s", id, file);
	if(readfile(path, buf, sizeof buf) < 0){
		fprintf(stderr, "FAIL  %s: cannot read %s\n", label, file);
		failures++;
		return;
	}
	check(label, buf, want);
}

static int
startjob(const char *src, char *id, int n)
{
	char path[64];

	if(clone(id, n) < 0)
		return -1;
	snprintf(path, sizeof path, "/mnt/%s/src", id);
	if(writefile(path, src) < 0)
		return -1;
	snprintf(path, sizeof path, "/mnt/%s/ctl", id);
	if(writefile(path, "start") < 0)
		return -1;
	return 0;
}

/* Start a job whose fs() resolves in the worker's own namespace. */
static int
startnsjob(const char *src, char *id, int n)
{
	char path[64];

	if(clone(id, n) < 0)
		return -1;
	snprintf(path, sizeof path, "/mnt/%s/src", id);
	if(writefile(path, src) < 0)
		return -1;
	snprintf(path, sizeof path, "/mnt/%s/ctl", id);
	if(writefile(path, "ns") < 0)
		return -1;
	if(writefile(path, "start") < 0)
		return -1;
	return 0;
}

static int
statusof(const char *id, char *buf, int n)
{
	char path[64];

	snprintf(path, sizeof path, "/mnt/%s/status", id);
	if(readfile(path, buf, n) < 0)
		return -1;
	return 0;
}

static int
statusis(const char *id, const char *want)
{
	char buf[64];

	if(statusof(id, buf, sizeof buf) < 0)
		return 0;
	return strncmp(buf, want, strlen(want)) == 0;
}

int
main(int argc, char **argv)
{
	const char *loop =
	    "var s=0; for(var i=0;i<10000000;i++) s+=i; s";
	char id1[32], id2[32], path[64];
	int fd, i, both;

	(void)argc;
	(void)argv;

	if(fork() == 0){
		char *av[4];

		av[0] = "/n/host/build/vp98/vp98-harvey.elf";
		av[1] = "-j";
		av[2] = "2";
		av[3] = NULL;
		exec(av[0], av);
		fprintf(stderr, "hclient: exec server: %s\n", strerror(errno));
		_exits("exec");
	}

	for(i = 0; i < 100; i++){
		sleep(1);
		fd = open("/srv/vp98", O_RDWR);
		if(fd >= 0)
			break;
	}
	if(fd < 0){
		fprintf(stderr, "hclient: server did not publish\n");
		return 1;
	}
	if(mount(fd, -1, "/mnt", MREPL, "", 'M') < 0){
		fprintf(stderr, "hclient: mount: %s\n", strerror(errno));
		return 1;
	}
	fprintf(stderr, "ok    mounted\n");

	runjob("print output", "print(6*7)", "out", "42");
	runjob("completion value", "40+2", "val", "42");
	runjob("JSON", "JSON.stringify({a:[1,2,3],b:\"x\"})", "val",
	    "{\"a\":[1,2,3],\"b\":\"x\"}");

	/* An exception must end the job in the error state. */
	{
		char id[32], buf[128];

		if(clone(id, sizeof id) == 0){
			snprintf(path, sizeof path, "/mnt/%s/src", id);
			if(writefile(path, "throw new Error(\"boom\")") == 0 &&
			   (snprintf(path, sizeof path, "/mnt/%s/ctl", id),
			    writefile(path, "run") == 0)){
				statusof(id, buf, sizeof buf);
				if(strncmp(buf, "error", 5) == 0)
					fprintf(stderr, "ok    exception status\n");
				else{
					fprintf(stderr, "FAIL  exception status [%s]\n", buf);
					failures++;
				}
				snprintf(path, sizeof path, "/mnt/%s/err", id);
				readfile(path, buf, sizeof buf);
				if(strstr(buf, "boom") != NULL)
					fprintf(stderr, "ok    exception text\n");
				else{
					fprintf(stderr, "FAIL  exception text [%s]\n", buf);
					failures++;
				}
			}else{
				fprintf(stderr, "FAIL  exception job setup\n");
				failures++;
			}
		}
	}

	/* Two pooled jobs: start both, then wait for both to finish. */
	if(startjob(loop, id1, sizeof id1) < 0 ||
	   startjob(loop, id2, sizeof id2) < 0){
		fprintf(stderr, "FAIL  start pooled jobs\n");
		return 1;
	}
	both = 0;
	{
		int overlap = 0;

		/* Tight poll, as test.rc does: the busy loops are short. */
		for(i = 0; i < 200000; i++){
			if(statusis(id1, "running") && statusis(id2, "running"))
				overlap = 1;
			if(statusis(id1, "ok") && statusis(id2, "ok")){
				both = 1;
				break;
			}
			if(statusis(id1, "error") || statusis(id2, "error"))
				break;
		}
		if(overlap)
			fprintf(stderr, "ok    two jobs ran at the same time\n");
		else{
			fprintf(stderr, "FAIL  jobs did not overlap\n");
			failures++;
		}
	}
	if(!both){
		fprintf(stderr, "FAIL  pooled jobs did not finish\n");
		failures++;
	}else{
		char buf[64];

		snprintf(path, sizeof path, "/mnt/%s/val", id1);
		readfile(path, buf, sizeof buf);
		check("pooled value 1", buf, "49999995000000");
		snprintf(path, sizeof path, "/mnt/%s/val", id2);
		readfile(path, buf, sizeof buf);
		check("pooled value 2", buf, "49999995000000");
	}

	/*
	 * Per-worker namespace.  Each worker bound its own directory at /,
	 * holding an "id" file; two concurrent jobs must therefore see
	 * different roots.
	 */
	{
		const char *nssrc =
		    "print(fs.read(\"/work/id\").trim()); setTimeout(function(){}, 800)";
		char a[64], b[64];
		int na = -1, nb = -1;

		if(startnsjob(nssrc, id1, sizeof id1) == 0 &&
		   startnsjob(nssrc, id2, sizeof id2) == 0){
			for(i = 0; i < 200000; i++){
				if(statusis(id1, "ok") && statusis(id2, "ok"))
					break;
				if(statusis(id1, "error") || statusis(id2, "error"))
					break;
			}
			snprintf(path, sizeof path, "/mnt/%s/out", id1);
			na = readfile(path, a, sizeof a);
			snprintf(path, sizeof path, "/mnt/%s/out", id2);
			nb = readfile(path, b, sizeof b);
			if(na > 0 && nb > 0){
				a[strcspn(a, "\n")] = 0;
				b[strcspn(b, "\n")] = 0;
			}
			if(na > 0 && nb > 0 && a[0] && b[0] &&
			   strcmp(a, b) != 0)
				fprintf(stderr,
				    "ok    workers have private namespaces (%s, %s)\n",
				    a, b);
			else{
				fprintf(stderr,
				    "FAIL  worker namespaces: [%s] [%s]\n", a, b);
				failures++;
			}
		}else{
			fprintf(stderr, "FAIL  namespace job setup\n");
			failures++;
		}
	}

	/* The default workspace path still works inside the worker's world. */
	runjob("workspace fs",
	    "fs.write(\"a.txt\",\"hi\"); print(fs.read(\"a.txt\"))", "out",
	    "hi");

	/* Absolute paths are still refused without the "ns" command. */
	runjob("ns is opt-in",
	    "try { fs.read(\"/work/id\") } catch(e) { print(e.message) }", "out",
	    "fs: absolute paths are not allowed");

	fprintf(stderr, "hclient: %s (%d failures)\n",
	    failures == 0 ? "PASS" : "FAIL", failures);
	return failures != 0;
}
