var d = new Dom("/dom");
var ticks = 0;

d.hello();
d.write([
    d.msg('c', Dom.cat([Dom.u32(1), Dom.u16(4), Dom.str("html")])),
    d.msg('c', Dom.cat([Dom.u32(2), Dom.u16(4), Dom.str("body")])),
    d.msg('n', Dom.cat([Dom.u32(1), Dom.u32(2)])),
    d.msg('t', Dom.cat([Dom.u32(2), Dom.u8(0), Dom.u16(8),
        Dom.str("hello il")])),
    d.msg('P', Dom.u16(0))
]);
d.pump();

/* The handle is deliberately left open across the run: reset must
 * close it, or this pump keeps reading the next session's messages. */
var iv = setInterval(function(){
    ticks++;
    var msgs = d.poll();
    for(var i = 0; i < msgs.length; i++){
        var m = msgs[i], p = m.payload;
        if(m.type === 'E' && Dom.get16(p, 4) === 1){
            print("reset event node=" + Dom.get32(p, 0) +
                " tick=" + ticks);
            clearInterval(iv);
            print("run ok");
            return;
        }
    }
    if(ticks > 100){
        clearInterval(iv);
        print("FAIL timeout waiting for event");
    }
}, 20);
