// Exercises d8's `sys` object: the file half of Inferno's Sys module,
// which is also this system's namespace and its 9P client.
let ents = sys.dirread("/dis");
print("dirread", ents.length > 0);
let st = sys.stat("/dis/ls.dis");
print("stat", st.name == "ls.dis" && st.dir == false && st.size > 0);

let fd = sys.open("/boot/rcmain", sys.OREAD);
let head = sys.read(fd, 16);
sys.close(fd);
print("read", head.startsWith("# rcmain"));

let out = sys.create("/mnt/js.txt", sys.OWRITE, 0666);
sys.write(out, "hello from js\n");
sys.close(out);
print("wrote", sys.stat("/mnt/js.txt").size == 14);
let back = sys.open("/mnt/js.txt", sys.OREAD);
print("back", sys.read(back, 64) == "hello from js\n");
sys.close(back);
print("remove", sys.remove("/mnt/js.txt") == 0);

print("mkdir", sys.mkdir("/mnt/jsd", 0777) == 0);
print("isdir", sys.stat("/mnt/jsd").dir == true);
sys.remove("/mnt/jsd");

// create(2) with DMDIR makes a directory, no mkdir dance needed.
let dd = sys.create("/mnt/jsd2", sys.OREAD, sys.DMDIR | 0777);
sys.close(dd);
print("createdir", sys.stat("/mnt/jsd2").dir == true);
sys.remove("/mnt/jsd2");

// seek is Plan 9's seek: an explicit offset on the channel.
let sf = sys.open("/boot/rcmain", sys.OREAD);
sys.seek(sf, 2, 0);
print("seek", sys.read(sf, 8) == "rcmain: ");
sys.close(sf);

// ORCLOSE: the file is removed when the last descriptor closes.
let oc = sys.create("/mnt/orclose.txt", sys.ORDWR | sys.ORCLOSE, 0666);
sys.write(oc, "scratch\n");
print("orclose there", sys.stat("/mnt/orclose.txt").size == 8);
sys.close(oc);
let gone = false;
try {
  sys.stat("/mnt/orclose.txt");
} catch (e) {
  gone = true;
}
print("orclose gone", gone);
print("done");
