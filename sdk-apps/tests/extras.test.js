const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

function launch(name, db = {}) {
    let seq = 0, now = 0, bad = false, delay = 0;
    const source = fs.readFileSync(path.join(__dirname,"../../sdk-examples/org.pico." + name,"main.js"), "utf8");
    const app = vm.runInNewContext(source + "\ncreateApp")({
        ui:{page:v=>v,text:label=>({label}),grid:v=>v,button:(id,label)=>({id,label})},
        store:{get:(k,v)=>db[k] ?? v,set:(k,v)=>{ if(bad) throw Error(); db[k] = structuredClone(v); }},
        tasks:{delay:ms=>{delay=ms;return ++seq;},cancel:()=>true},
        clock:{monotonic:()=>now},
        library:{pick:()=>++seq}
    });
    app.onStart();
    const fire = e=>app.onEvent(e);
    return {fire, tap:id=>fire({type:"action",id}), set:v=>{now=v;}, fail:()=>{bad=true;},
        finish:(value,id=seq)=>fire({type:"result",taskId:id,ok:true,value}),
        delay:()=>delay,view:()=>JSON.stringify(app.render())};
}

test("reading list orders a hundred books, rejects duplicates, preserves state on write failure",()=>{
    const db={}, a=launch("readlist",db);
    for (let i=0;i<101;i++) {
        a.tap("add");
        a.finish({bookId:"wrong",title:"迟到"}, 999);
        a.finish({bookId:String(i),title:"书"+i});
    }
    assert.equal(db.list.length,100);
    assert.equal(db.list[0].id,"99");
    assert.match(a.view(),/清单已满/);
    a.tap("add");a.finish({bookId:"92",title:"书92"});
    assert.match(a.view(),/已在清单/);
    a.tap("up");a.tap("toggle");
    assert.deepEqual(db.list[6],{id:"92",title:"书92",done:true});
    assert.match(a.view(),/已读   书92/);
    a.tap("item6");a.tap("ask");
    assert.equal(a.fire({type:"back"}),true);
    a.tap("remove");
    assert.equal(db.list.length,100);
    a.tap("ask");a.tap("remove");
    assert.equal(db.list.length,99);
    a.tap("item0");a.fail();a.tap("toggle");
    assert.match(a.view(),/保存失败/);
    assert.equal(db.list[0].done,false);
    assert.match(launch("readlist",db).view(),/待读 99/);
});

test("timer follows elapsed time across slow paints, pause, late events and reset",()=>{
    const a=launch("desk");
    a.tap("m5");a.tap("start");assert.equal(a.delay(),60000);
    a.set(121230);a.finish();
    assert.equal(a.delay(),58770);
    assert.match(a.view(),/剩余  3 /);
    a.tap("pause");a.set(601230);a.tap("start");
    a.finish(null,2);assert.match(a.view(),/剩余  3 /);
    a.set(780001);a.finish();
    assert.match(a.view(),/已完成/);
    a.tap("reset");assert.match(a.view(),/剩余  5 /);
});

test("score limits, reset confirmation and note persistence",()=>{
    const db={}, a=launch("desk",db);
    a.tap("score");
    for(let i=0;i<1002;i++){a.tap("0+");a.tap("1-");}
    a.tap("clear");a.fire({type:"back"});
    assert.deepEqual(db.desk.score,[999,0]);
    a.tap("notes");a.tap("n3");
    const b=launch("desk",db);
    b.tap("notes");assert.match(b.view(),/完成   写读后感/);
    b.tap("score");b.tap("clear");b.tap("yes");
    assert.deepEqual(db.desk.score,[0,0]);
    b.fail();b.tap("0+");assert.match(b.view(),/无法保存/);
    assert.deepEqual(db.desk.score,[0,0]);
});

test("unreadable saved state cannot be overwritten on the first tap",()=>{
    for(const name of ["desk","readlist"]){
        const db={desk:{},list:[null]},a=launch(name,db);
        a.tap("m5");a.tap("add");a.finish({bookId:"1",title:"x"});
        assert.deepEqual(db,{desk:{},list:[null]});
        assert.match(a.view(),/读取失败/);
    }
});
