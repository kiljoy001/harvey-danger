var d = new Dom("/dom");
var fail = 0;

function bad(s){
    print("FAIL " + s);
    fail = 1;
}

d.hello();

var msgs = [];
msgs.push(d.msg('c', Dom.cat([Dom.u32(1), Dom.u16(4), Dom.str("html")])));
msgs.push(d.msg('c', Dom.cat([Dom.u32(2), Dom.u16(4), Dom.str("body")])));
msgs.push(d.msg('n', Dom.cat([Dom.u32(1), Dom.u32(2)])));
msgs.push(d.msg('a', Dom.cat([Dom.u32(2), Dom.u16(2), Dom.str("id"),
    Dom.u16(4), Dom.str("main")])));
msgs.push(d.msg('t', Dom.cat([Dom.u32(2), Dom.u8(0), Dom.u16(8),
    Dom.str("hello il")])));
msgs.push(d.msg('P', Dom.u16(0)));
d.write(msgs);

var got = [];
while(got.length < 3){
    var r = d.read();
    for(var i = 0; i < r.length; i++)
        got.push(r[i]);
}

var seen = {S: 0, Q: 0, E: 0};
for(var i = 0; i < got.length; i++){
    var m = got[i], p = m.payload;
    seen[m.type] = (seen[m.type] || 0) + 1;
    if(m.type === 'S'){
        if(p[0] !== 1)
            bad("sync version " + p[0]);
        if(!(m.spec & 0x80))
            bad("sync flow bit");
        print("ok sync v" + p[0] + " win=" + Dom.get16(p, 4) +
            " credit=" + Dom.get32(p, 6));
    }else if(m.type === 'Q'){
        if(Dom.get32(p, 0) !== 1)
            bad("reply request");
        if(p[4] !== 0)
            bad("reply status " + p[4]);
        var n = Dom.get16(p, 5);
        var body = "";
        for(var j = 0; j < n; j++)
            body += String.fromCharCode(p[7+j]);
        if(body !== "ok")
            bad("reply body " + body);
        print("ok reply " + body);
    }else if(m.type === 'E'){
        if(Dom.get32(p, 0) !== 2)
            bad("event node " + Dom.get32(p, 0));
        if(Dom.get16(p, 4) !== 1)
            bad("event kind " + Dom.get16(p, 4));
        if(Dom.get32(p, 6) !== 7)
            bad("event listener " + Dom.get32(p, 6));
        print("ok event node=" + Dom.get32(p, 0) + " kind=" +
            Dom.get16(p, 4) + " listener=" + Dom.get32(p, 6));
    }else
        bad("unexpected " + m.type);
}

if(seen.S !== 1 || seen.Q !== 1 || seen.E !== 1)
    bad("missing messages");

d.write([d.ackmsg()]);
print(fail ? "result FAIL" : "result PASS");
