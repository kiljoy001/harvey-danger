var d = new Dom("/dom");
var ticks = 0, pumping = false, fail = 0, got = [];

function bad(s){
    print("FAIL " + s);
    fail = 1;
}

d.hello();
d.write([
    d.msg('c', Dom.cat([Dom.u32(1), Dom.u16(4), Dom.str("html")])),
    d.msg('c', Dom.cat([Dom.u32(2), Dom.u16(4), Dom.str("body")])),
    d.msg('n', Dom.cat([Dom.u32(1), Dom.u32(2)])),
    d.msg('a', Dom.cat([Dom.u32(2), Dom.u16(2), Dom.str("id"),
        Dom.u16(4), Dom.str("main")])),
    d.msg('t', Dom.cat([Dom.u32(2), Dom.u8(0), Dom.u16(8),
        Dom.str("hello il")])),
    d.msg('P', Dom.u16(0))
]);

/* Registered before the blocking read.  vp98 only runs timers after
 * the top-level script returns, so this must show zero ticks if the
 * read really blocks. */
var iv = setInterval(function(){
    ticks++;
    if(!pumping)
        return;
    var msgs = d.poll();
    for(var i = 0; i < msgs.length; i++){
        var m = msgs[i], p = m.payload;
        if(m.type === 'E' && Dom.get16(p, 4) === 2){
            print("pump tick " + ticks + " event node=" +
                Dom.get32(p, 0));
            clearInterval(iv);
            d.write([d.ackmsg()]);
            try{
                d.h.close();
                print("close ok");
            }catch(e){
                bad("close: " + e);
            }
            print(fail ? "result FAIL" : "result PASS");
            return;
        }
    }
    if(ticks > 100){
        clearInterval(iv);
        bad("timeout waiting for event");
        print("result FAIL");
    }
}, 20);

var t0 = sched.now();
while(got.length < 3){
    var r = d.read();
    for(var i = 0; i < r.length; i++)
        got.push(r[i]);
}
var dt = sched.now() - t0;
print("blocking ticks=" + ticks + " elapsed=" + dt);
if(ticks !== 0)
    bad("timer ran during blocking read");
if(dt < 300)
    bad("read did not block long enough (" + dt + "ms)");
if(got.length !== 3)
    bad("phase A got " + got.length + " messages");
for(var i = 0; i < got.length; i++){
    var m = got[i], p = m.payload;
    if(m.type === 'S')
        print("ok phase A sync");
    else if(m.type === 'Q')
        print("ok phase A reply");
    else if(m.type === 'E' && Dom.get16(p, 4) === 1)
        print("ok phase A event kind=1");
    else{
        bad("phase A unexpected " + m.type);
    }
}

/* Now the channel is pumped, so polling never blocks the timer. */
pumping = true;
d.pump();
