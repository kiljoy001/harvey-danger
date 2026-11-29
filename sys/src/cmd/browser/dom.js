/*
 * dom.js -- the page side of the IL-shaped channel.
 *
 * This is the prototype prelude: a message is one 18-byte header
 * (big-endian) followed by a payload.  The header's type byte is the
 * message letter.  encode() seals the checksum, decode() verifies the
 * length, checksum and sequence before returning a message.
 *
 * It uses one open handle for the life of the page, as the browser
 * channel requires.
 */

var Dom = (function(){
    var HDR = 18;

    function u8(n){
        var b = new Uint8Array(1);
        b[0] = n & 255;
        return b;
    }

    function u16(n){
        var b = new Uint8Array(2);
        new DataView(b.buffer).setUint16(0, n & 0xffff, false);
        return b;
    }

    function u32(n){
        var b = new Uint8Array(4);
        new DataView(b.buffer).setUint32(0, n >>> 0, false);
        return b;
    }

    function utf8(s){
        var out = [], i, c, d, cp;
        for(i = 0; i < s.length; i++){
            c = s.charCodeAt(i);
            if(c < 0x80)
                out.push(c);
            else if(c < 0x800)
                out.push(0xc0 | (c>>6), 0x80 | (c&0x3f));
            else if(c >= 0xd800 && c <= 0xdbff && i+1 < s.length){
                d = s.charCodeAt(++i);
                cp = 0x10000 + ((c-0xd800)<<10) + (d-0xdc00);
                out.push(0xf0 | (cp>>18), 0x80 | ((cp>>12)&0x3f),
                    0x80 | ((cp>>6)&0x3f), 0x80 | (cp&0x3f));
            }else
                out.push(0xe0 | (c>>12), 0x80 | ((c>>6)&0x3f),
                    0x80 | (c&0x3f));
        }
        return new Uint8Array(out);
    }

    function cat(parts){
        var n = 0, o = 0, b, i;
        for(i = 0; i < parts.length; i++)
            n += parts[i].length;
        b = new Uint8Array(n);
        for(i = 0; i < parts.length; i++){
            b.set(parts[i], o);
            o += parts[i].length;
        }
        return b;
    }

    function cksum(b){
        var s = 0, i;
        for(i = 0; i + 1 < b.length; i += 2)
            s += (b[i]<<8) | b[i+1];
        if(b.length & 1)
            s += b[b.length-1]<<8;
        while(s>>16)
            s = (s & 0xffff) + (s>>16);
        return s;
    }

    function seal(b){
        var dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
        dv.setUint16(0, 0, false);
        dv.setUint16(0, (~cksum(b)) & 0xffff, false);
        return b;
    }

    function check(b){
        if(b.length < HDR)
            return false;
        if(get16(b, 2) !== b.length)
            return false;
        return cksum(b) === 0xffff;
    }

    function get16(b, o){
        return (b[o]<<8) | b[o+1];
    }

    function get32(b, o){
        return ((b[o]<<24) | (b[o+1]<<16) | (b[o+2]<<8) | b[o+3]) >>> 0;
    }

    function Dom(path){
        this.h = fs.open(path, "r+");
        this.seq = 1;
        this.ack = 0;
        this.rack = 0;
        this.credit = 0;
        this.pending = new Uint8Array(0);
    }

    Dom.prototype.msg = function(type, payload, spec){
        var n = HDR + payload.length;
        var b = new Uint8Array(n);
        var dv = new DataView(b.buffer);

        dv.setUint16(2, n, false);
        b[4] = type.charCodeAt(0);
        b[5] = spec || 0;
        dv.setUint16(6, 0, false);
        dv.setUint16(8, 0, false);
        dv.setUint32(10, this.seq++, false);
        dv.setUint32(14, this.ack, false);
        b.set(payload, HDR);
        return seal(b);
    };

    Dom.prototype.write = function(msgs){
        var n = 0, o = 0, b, i;
        for(i = 0; i < msgs.length; i++)
            n += msgs[i].length;
        b = new Uint8Array(n);
        for(i = 0; i < msgs.length; i++){
            b.set(msgs[i], o);
            o += msgs[i].length;
        }
        this.h.write(b);
    };

    Dom.prototype.send = function(type, payload, spec){
        this.write([this.msg(type, payload, spec)]);
    };

    Dom.prototype.hello = function(){
        this.send('S', cat([u8(1), u8(0), u16(16384), u16(16),
            u32(65536)]), 0x80);
    };

    Dom.prototype.ackmsg = function(){
        return this.msg('K', u32(this.credit));
    };

    Dom.prototype.pump = function(){
        this.h.pump();
    };

    Dom.prototype._split = function(){
        var out = [], b, n, m, id, hex, k;

        for(;;){
            b = this.pending;
            if(b.length < HDR)
                break;
            n = get16(b, 2);
            if(n < HDR || n > 65535){
                hex = "";
                for(k = 0; k < b.length && k < 40; k++)
                    hex += (b[k] < 16 ? "0" : "") + b[k].toString(16);
                throw new Error("dom: bad frame length " + n +
                    " len=" + b.length + " hex=" + hex);
            }
            if(b.length < n)
                break;
            m = b.slice(0, n);
            this.pending = b.slice(n);
            if(!check(m))
                throw new Error("dom: bad checksum or length");
            id = get32(m, 10);
            if(id !== this.rack + 1)
                throw new Error("dom: sequence " + id +
                    " want " + (this.rack + 1));
            this.rack = id;
            this.ack = id;
            this.credit += n;
            out.push({
                type: String.fromCharCode(m[4]),
                spec: m[5],
                id: id,
                ack: get32(m, 14),
                payload: m.slice(HDR),
                len: n
            });
        }
        return out;
    };

    Dom.prototype.read = function(timeout){
        var t = (timeout === undefined) ? -1 : timeout;
        var out, r, nb;

        for(;;){
            out = this._split();
            if(out.length)
                return out;
            r = new Uint8Array(this.h.readbytes(4096, t < 0 ? -1 : t));
            if(!r.length){
                if(t < 0)
                    throw new Error("dom: channel closed");
                return out;
            }
            nb = new Uint8Array(this.pending.length + r.length);
            nb.set(this.pending, 0);
            nb.set(r, this.pending.length);
            this.pending = nb;
            if(t === 0)
                return this._split();
        }
    };

    Dom.prototype.poll = function(){
        return this.read(0);
    };

    Dom.u8 = u8;
    Dom.u16 = u16;
    Dom.u32 = u32;
    Dom.str = utf8;
    Dom.cat = cat;
    Dom.get16 = get16;
    Dom.get32 = get32;
    Dom.check = check;

    return Dom;
})();
