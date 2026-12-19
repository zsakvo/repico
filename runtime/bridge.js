// Firmware bootstrap. Its return value lives in a GC root owned by the host.
// Neither the bindings nor the dispatcher are properties of the global object.
(function (host) {
    var app;
    var parse = JSON.parse, stringify = JSON.stringify;
    var isArray = Array.isArray, floor = Math.floor, string = String;

    function fail(code) {
        var e = new Error(code);
        e.code = code;
        e.retryable = code === "BUSY" || code === "OFFLINE" ||
            code === "TIMEOUT" || code === "IO";
        throw e;
    }

    function encode(value) {
        var data;
        try { data = stringify(value); } catch (e) { fail("INVALID"); }
        if (typeof data !== "string") fail("INVALID");
        return data;
    }

    function checkedKey(key) {
        if (typeof key !== "string" || !key.length) fail("INVALID");
        if (key.length > 80) fail("LIMIT");
        return "$" + key;
    }

    function read() {
        var data = host.read();
        if (data[0] !== "{") fail(data);
        try { return parse(data); } catch (e) { fail("IO"); }
    }

    function asyncCall(submit, count) {
        return function (a, b) {
            var args = count === 0 ? [] : count === 1 ? [a] : [a, b];
            var id = submit(encode(args));
            if (typeof id !== "number") fail(id);
            return id;
        };
    }

    var sdk = {
        clock: {
            now: function () { return parse(host.date()); },
            monotonic: host.monotonic
        },
        store: {
            get: function (key, fallback) {
                var k = checkedKey(key), db = read();
                return Object.prototype.hasOwnProperty.call(db,k) ? db[k] : fallback;
            },
            set: function (key, value) {
                var k = checkedKey(key), db = read();
                db[k] = parse(encode(value));
                var error = host.write(encode(db));
                if (error) fail(error);
            }
        },
        tasks: {
            delay: function (ms) {
                var id = host.delay(ms);
                if (typeof id !== "number") fail(id);
                return id;
            },
            cancel: function (id) {
                var result = host.cancel(id);
                if (typeof result !== "boolean") fail(result);
                return result;
            }
        },
        library: {pick: asyncCall(host.pick, 0), list: asyncCall(host.list, 1)},
        net: {connect: asyncCall(host.connect, 0), request: asyncCall(host.request, 1)},
        assets: {
            preview: asyncCall(host.preview, 2),
            applyCover: asyncCall(host.applyCover, 2),
            installFont: asyncCall(host.installFont, 1)
        },
        accounts: {open: asyncCall(host.open, 1), clear: asyncCall(host.clear, 1)},
        imports: {
            file: asyncCall(host.importFile, 2),
            begin: asyncCall(host.begin, 1),
            append: asyncCall(host.append, 2),
            commit: asyncCall(host.commit, 1),
            list: asyncCall(host.checkpoints, 1),
            discard: asyncCall(host.discard, 1)
        },
        reading: {days:asyncCall(host.days,0), excerpts:asyncCall(host.excerpts,1)},
        dictionary: {lookup:asyncCall(host.lookup,1)},
        standby: {apply:asyncCall(host.apply,1)},
        fonts: {
            list:asyncCall(host.fontsList,0), preview:asyncCall(host.fontPreview,1),
            apply:asyncCall(host.fontApply,2), remove:asyncCall(host.fontRemove,1)
        },
        device: {info:asyncCall(host.deviceInfo,0), refresh:asyncCall(host.deviceRefresh,0)},
        ui: {
            page: function (p) {
                if (!p || !isArray(p.children)) fail("INVALID");
                if (p.layout && p.layout !== "plain" && p.layout !== "hero" && p.layout !== "list")
                    fail("INVALID");
                return {kind:"page", title:p.title, children:p.children, layout:p.layout,
                    footer:p.footer, pager:p.pager, overlay:p.overlay};
            },
            text: function (v,o) {
                return {kind:"text",label:string(v),style:o && o.style,height:o && o.height};
            },
            button: function (id,label,o) {
                if (typeof id !== "string" || !id || typeof label !== "string") fail("INVALID");
                return {kind:"button",id:id,label:label,primary:o && o.primary,disabled:o && o.disabled};
            },
            grid: function (g) {
                if (!g || !isArray(g.items)) fail("INVALID");
                integer(g.columns,1,12);
                return {kind:"grid",columns:g.columns,items:g.items,imageRows:g.imageRows,
                    style:g.style,rowHeight:g.rowHeight};
            },
            qr: function (text) {
                var error = host.checkQr(text);
                if (error) fail(error);
                return {kind:"qr",label:text};
            },
            image: function (handle) {
                if (typeof handle !== "string" || !handle) fail("INVALID");
                return {kind:"image",image:handle};
            },
            list: function (o) { return collection("list",o,160); },
            tabs: function (o) { return collection("tabs",o,5); },
            pager: function (o) {
                if (!o) fail("INVALID");
                integer(o.total,1,999999);
                integer(o.page,1,o.total);
                return {kind:"pager",page:o.page,total:o.total,prev:o.prev,next:o.next};
            },
            progress: function (o) {
                if (!o || !(typeof o.value === "number" && o.value >= 0 && o.value <= 1))
                    fail("INVALID");
                return {kind:"progress",label:o.label,value:floor(o.value*1000)};
            },
            "switch": function (o) {
                if (!o || !o.id || typeof o.checked !== "boolean") fail("INVALID");
                return {kind:"switch",label:o.label,id:o.id,checked:o.checked,disabled:o.disabled};
            },
            emptyState: function (o) {
                if (!o || !o.title) fail("INVALID");
                return {kind:"empty",title:o.title,detail:o.detail};
            },
            dialog: function (o) {
                if (!o || !o.title || !isArray(o.buttons)) fail("INVALID");
                integer(o.buttons.length,1,2);
                return {kind:"dialog",title:o.title,message:o.message,buttons:o.buttons};
            },
            confirm: function (o) {
                if (!o || !o.confirm || !o.cancel) fail("INVALID");
                return sdk.ui.dialog({title:o.title,message:o.message,buttons:[o.cancel,o.confirm]});
            },
            sheet: function (o) { return collection("sheet",o,9); },
            touchpad: function (o) {
                if (!o) fail("INVALID");
                integer(o.columns,1,12);
                integer(o.rows,1,20);
                var count=o.columns*o.rows, items=[], marked=o.marked || [];
                if (count>160 || !isArray(marked) || marked.length>160) fail("LIMIT");
                for (var i=0;i<count;i++) items.push({id:(o.prefix || "touch.")+i,
                    label:string(i+1),marked:marked.indexOf(i)>=0});
                return sdk.ui.grid({columns:o.columns,style:"touchpad",rowHeight:o.rowHeight || 88,items:items});
            }
        }
    };

    function integer(n,min,max) {
        if (typeof n !== "number" || n !== floor(n) || n<min || n>max) fail("INVALID");
        return n;
    }

    function collection(kind,o,max) {
        if (!o || !isArray(o.items) || (!o.items.length && kind!=="list")) fail("INVALID");
        if (o.items.length>max) fail("LIMIT");
        return {kind:kind,title:o.title,style:o.style,items:o.items,selected:o.selected,rowHeight:o.rowHeight};
    }

    // Every painted rectangle is also its hit box. Native nodes retain no JS references.
    function put(role,x,y,w,h,o,flags,value) {
        host.node(role,x,y,w,h,o.label===undefined ? o.title || "" : string(o.label),
            o.disabled ? "" : o.id || "",o.image || "",o.detail || "",flags || 0,value || 0);
    }

    function buttons(items,x,y,width,gap) {
        var count=integer(items.length,1,3), w=floor((width-gap*(count-1))/count);
        for (var i=0;i<count;i++) {
            var item=items[i];
            if (!item || !item.id || typeof item.label !== "string") fail("INVALID");
            put(item.primary && !item.disabled ? 6 : 2,x+i*(w+gap),y,w,76,item,item.disabled ? 8 : 0);
        }
    }

    function pager(p) {
        var total=integer(p.total,1,999999), page=integer(p.page,1,total);
        put(2,40,990,188,76,{label:"上一页",id:p.prev,disabled:page<=1},page>1 && p.prev ? 0 : 8);
        put(9,248,990,188,76,{label:page+" / "+total});
        put(2,456,990,188,76,{label:"下一页",id:p.next,disabled:page>=total},page<total && p.next ? 0 : 8);
    }

    function grid(n,y,h) {
        var cols=n.columns, items=n.items, role=n.role;
        for (var i=0;i<items.length;i++) {
            var row=floor(i/cols), col=i%cols, item=items[i];
            var left=floor(604*col/cols), right=floor(604*(col+1)/cols);
            var kind=role;
            if (role===12) {
                if (!row) kind=17;
                else if (row===n.rows-1) kind=18;
                else if ((row===2 || row===n.rows-3) && (col===2 || col===cols-3) ||
                         cols%2 && row===(n.rows-1)/2 && col===row) kind=19;
            }
            var flags=(item.selected ? 1 : 0)+(item.marked ? 2 : 0)+(item.win ? 4 : 0);
            if (item.disabled) flags+=8;
            put(kind,40+left,y+row*h,right-left,h,item,flags,
                role===25 ? integer(item.shade,0,15) : role===32 ? percent(item) : 0);
        }
    }

    function percent(item) {
        return item.progress==null ? 0 : 1+integer(item.progress,0,100);
    }
    function rows(items,x,y,w,h,role) {
        for (var i=0;i<items.length;++i) {
            var item=items[i];
            put(role || 7,x,y+i*h,w,h,item,(item.disabled ? 8 : 0)+(role===33 && item.current ? 2 : 0),
                role===31 || role===34 ? percent(item) : 0);
        }
    }

    function overlay(o) {
        put(26,0,160,684,1056,{});
        if (o.kind==="dialog") {
            put(27,44,424,596,344,{title:o.title,detail:o.message});
            buttons(o.buttons,72,656,540,20);
        } else if (o.kind==="sheet") {
            var h=120+96*o.items.length, top=1216-h;
            put(28,16,top,652,h,o);
            rows(o.items,48,top+80,588,96);
        } else fail("INVALID");
    }

    function gridSlot(n) {
        var items=n.items, cols=integer(n.columns,1,12), style=n.style;
        if (!isArray(items) || items.length>160) fail("LIMIT");
        var role=3, h=cols>6 ? 54 : 76, art=n.imageRows;
        for (var i=0;i<items.length;i++) {
            if (!items[i]) fail("INVALID");
            if (items[i].image) art=true;
        }
        if (style==="books") {
            if (cols>3) fail("INVALID");
            role=32; h=320;
        } else if (style==="image" || art) { role=10; h=224; }
        else if (style==="tiles") { role=11; h=140; }
        else if (style==="board") { role=12; h=54; }
        else if (style==="directions") { role=16; h=60; }
        else if (style==="palette") role=25;
        else if (style==="touchpad") role=29;
        else if (style && style!=="plain") fail("INVALID");
        h=integer(n.rowHeight===undefined ? h : n.rowHeight,role===10 ? 112 : role===32 ? 220 : 50,400);
        return {columns:cols,items:items,role:role,h:h,rows:floor((items.length+cols-1)/cols)};
    }

    function slot(n,layout,index) {
        var role,h,count=1;
        if (!n) fail("INVALID");
        if (n.kind==="text") {
            role=n.style==="frontispiece" ? 36 : n.style==="hint" ? 9 : n.style==="subtitle" ? 13 :
                n.style==="metric" ? 14 : n.style==="title" ? 30 :
                layout==="hero" && !index ? 8 : layout==="list" ? 13 : 1;
            h=role===36 ? 444 : integer(n.height || (role===8 ? 420 : 56),50,500);
        } else if (n.kind==="button") {
            role=layout==="list" ? 7 : n.primary && !n.disabled ? 6 : 2;
            h=role===7 ? 96 : 76;
        } else if (n.kind==="image") { role=4; h=224; }
        else if (n.kind==="qr") { role=5; h=400; }
        else if (n.kind==="grid") return gridSlot(n);
        else if (n.kind==="list") {
            role=n.style==="books" ? 31 : n.style==="chapters" ? 33 : n.style==="feature" ? 34 : 7;
            h=integer(n.rowHeight || (role===34 ? 160 : 96),role===34 ? 144 : role===31 ? 96 : 64,160);
            count=n.items.length;
        } else if (n.kind==="tabs") { role=20; h=72; }
        else if (n.kind==="progress") { role=21; h=80; }
        else if (n.kind==="switch") { role=22; h=80; }
        else if (n.kind==="empty") { role=23; h=260; }
        else fail("INVALID");
        return {h:h,role:role,rows:count};
    }

    function layout(p) {
        if (!p || p.kind!=="page" || !isArray(p.children)) fail("INVALID");
        var nodes=p.children, count=nodes.length, footer=p.footer || [], slots=[];
        if (count>160 || !isArray(footer) || footer.length>3) fail("LIMIT");
        var total=0,i;
        for (i=0;i<count;i++) {
            var s=slot(nodes[i],p.layout,i);
            slots.push(s);
            total+=s.h*s.rows;
        }
        var y=176;
        if (total>(p.pager ? 808 : footer.length ? 900 : 1020)) fail("LIMIT");
        host.node(0,0,0,684,160,p.title || "","","","",0,0);
        for (i=0;i<count;i++) {
            var spec=slots[i], n=nodes[i], h=spec.h;
            if (n.kind==="grid") grid(spec,y,h);
            else if (n.kind==="list") rows(n.items,40,y,604,h,spec.role);
            else if (n.kind==="tabs") {
                var cols=n.items.length;
                var compact=n.style==="compact";
                if (compact) {
                    if (cols!==2) fail("INVALID");
                    put(13,40,y,302,h,{label:n.title || ""});
                }
                for (var j=0;j<cols;j++) {
                    var left=floor(604*j/cols), right=floor(604*(j+1)/cols);
                    if (compact) put(35,360+j*142,y,142,h,n.items[j],n.items[j].id===n.selected ? 1 : 0,j);
                    else put(20,40+left,y,right-left,h,n.items[j],n.items[j].id===n.selected ? 1 : 0);
                }
            } else put(spec.role,40,y,604,h,n,(n.checked ? 1 : 0)+(n.disabled ? 8 : 0),n.value);
            y+=h*spec.rows;
        }
        if (p.pager) pager(p.pager);
        if (footer.length) buttons(footer,40,1090,604,footer.length===2 ? 24 : 20);
        if (p.overlay) overlay(p.overlay);
    }

    return function (kind, arg) {
        if (kind === 0) {
            app = arg(sdk);
            if (!app || typeof app.render !== "function") fail("INVALID");
            if (app.onStart) app.onStart({});
        } else if (kind === 1) {
            layout(app.render());
        } else if (kind === 2) {
            if (app.onStop) app.onStop("exit");
        } else if (app.onEvent) {
            var event = kind === 3 ? {type:"back"} :
                kind === 4 ? {type:"action", id:arg} :
                kind === 6 ? {type:"swipe", direction:arg} : parse(arg);
            return app.onEvent(event) === true;
        }
    };
})
