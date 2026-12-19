// Configure a public HTTPS folder, e.g. https://books.example.org/dav/ .
// Add only the origin (https://books.example.org) to manifest.json.
function createApp(sdk) {
    var dav = "";
    if (dav && dav.charAt(dav.length-1)!=="/") dav+="/";
    var catalog = "https://www.gutenberg.org/ebooks/search.opds/?";
    var ui = sdk.ui, tab = "opds", history = [], current = null;
    var job = null, notice = "", failed = null, perPage = 7;

    function xml(s) {
        return s.replace(/&lt;/g,"<").replace(/&gt;/g,">").replace(/&quot;/g,'"')
            .replace(/&apos;/g,"'").replace(/&#39;/g,"'").replace(/&amp;/g,"&");
    }

    function label(s) {
        return xml(s.replace(/<[^>]*>/g,"")).replace(/\s+/g," ").trim().slice(0,100);
    }

    function attr(tag,key) {
        var m = new RegExp("\\s"+key+"\\s*=\\s*[\"']([^\"']*)[\"']","i").exec(tag);
        return m ? xml(m[1]) : "";
    }

    function value(text,name) {
        var key = "(?:[\\w.-]+:)?"+name;
        var m = new RegExp("<"+key+"(?:\\s[^>]*)?>([\\s\\S]*?)</"+key+"\\s*>","i").exec(text);
        return m ? (name==="href" ? xml(m[1].trim()) : label(m[1])) : "";
    }

    // Resolve only HTTPS links on the selected source. A feed cannot choose
    // another origin, traverse parent directories or inject request headers.
    function link(base,ref) {
        var site = /^https:\/\/[a-z0-9.-]+(?::[0-9]+)?/.exec(base);
        if (!site || !ref || ref.length>2048 || /[\s\\#]/.test(ref) ||
            /(^|\/)(\.|%2e){1,2}(\/|$)/i.test(ref) || /%2f|%5c/i.test(ref)) return "";
        if (ref.indexOf(site[0]+"/")===0) return ref;
        if (/^[a-z]+:|^\/\//i.test(ref)) return "";
        if (ref.charAt(0)==="/") return site[0]+ref;
        var clean = base.split("?")[0];
        if (ref.charAt(0)==="?") return clean+ref;
        return clean.slice(0,clean.lastIndexOf("/")+1)+ref;
    }

    function makeName(title,ext) {
        var clean = title.replace(/\.(txt|epub)$/i,"").replace(/[\\\/:*?"<>|~]/g,"_")
            .replace(/^[. ]+/,"").slice(0,36);
        return (clean || "新书")+ext;
    }

    function opds(text,base) {
        var entries = /<(?:[\w.-]+:)?entry\b[^>]*>([\s\S]*?)<\/(?:[\w.-]+:)?entry\s*>/gi;
        var links = /<(?:[\w.-]+:)?link\b[^>]*>/gi;
        var rows = [], match, item, next = "";
        while ((match=links.exec(text))) {
            if (attr(match[0],"rel")==="next") {
                next=link(base,attr(match[0],"href"));
                break;
            }
        }
        while (rows.length<100 && (match=entries.exec(text))) {
            var body=match[1], title=value(body,"title"), category=null, file=null;
            if (!title) continue;
            links.lastIndex=0;
            while ((item=links.exec(body))) {
                var tag=item[0], rel=attr(tag,"rel"), type=attr(tag,"type").split(";")[0].trim();
                if (type!=="application/atom+xml" && type!=="application/epub+zip" &&
                    type!=="text/plain") continue;
                var url=link(base,attr(tag,"href"));
                if (!url) continue;
                if (type==="application/atom+xml") {
                    if (!category && rel!=="related" && rel!=="self")
                        category={title:title,url:url,detail:value(body,"content") || "打开书目"};
                } else if (!file && /\/acquisition(?:\/open-access)?$/.test(rel)) {
                    var ext=type==="text/plain" ? ".txt" : ".epub";
                    var bytes=Number(attr(tag,"length"));
                    file={title:title,url:url,name:makeName(title,ext),
                        detail:"下载 "+ext.slice(1).toUpperCase()+(bytes>0 ? " · "+Math.ceil(bytes/1024)+" KB" : "")};
                }
            }
            if (file || category) rows.push(file || category);
        }
        if (next && next!==base) rows.push({title:"更多书目",url:next,detail:"载入下一批"});
        return rows;
    }

    function webdav(text,base) {
        var entries=/<(?:[\w.-]+:)?response\b[^>]*>([\s\S]*?)<\/(?:[\w.-]+:)?response\s*>/gi;
        var rows=[],m;
        while (rows.length<100 && (m=entries.exec(text))) {
            var href=value(m[1],"href"), url=link(base,href);
            if (!url || url===base || url.indexOf(base)!==0) continue;
            var leaf=url.slice(base.length).replace(/\/$/,"");
            if (!leaf || leaf.indexOf("/")>=0) continue;
            var title=value(m[1],"displayname") || leaf;
            if (/<(?:[\w.-]+:)?collection\b/i.test(m[1]))
                rows.push({title:title,detail:"文件夹",url:url.replace(/\/?$/,"/")});
            else if (/\.(txt|epub)$/i.test(leaf)) {
                var ext=leaf.slice(leaf.lastIndexOf(".")).toLowerCase();
                rows.push({title:title,name:makeName(title,ext),url:url,detail:"下载 "+ext.slice(1).toUpperCase()});
            }
        }
        return rows;
    }

    function fail(code) {
        var messages={DENIED:"未授权或已取消",STALE:"书库已有同名文件",OFFLINE:"尚未连接无线网络",
            LIMIT:"已超过设备容量限制",INVALID:"文件或目录格式不支持",HTTP:"服务器拒绝了请求",
            MEDIA_GONE:"存储卡已移除",NO_SPACE:"存储卡剩余空间不足",TIMEOUT:"网络请求超时"};
        notice=messages[code] || "无法完成操作，请检查网络或存储卡";
        if (code==="CANCELLED" || code==="DENIED") notice="";
        else if (code==="OFFLINE" || code==="TIMEOUT" || code==="IO") failed=job.entry;
        job=null;
    }

    function fetch(item) {
        notice="";
        failed=null;
        job={entry:item,phase:"connect",value:0};
        try { job.id=sdk.net.connect(); } catch(e) { fail(e.code); }
    }

    function finish(e) {
        if (!job || job.id!==e.taskId) return;
        if (e.type==="progress") {
            job.value=e.total ? e.completed/e.total : 0;
            return;
        }
        if (!e.ok) { fail(e.error.code); return; }
        var item=job.entry;
        try {
            if (job.phase==="connect") {
                job.phase="request";
                job.id=sdk.net.request({url:item.url,response:item.name ? "stream" : "text",
                    method:tab==="dav" && !item.name ? "PROPFIND" : "GET"});
            } else if (job.phase==="save") {
                notice="已导入，退出后书架将更新";
                job=null;
            } else if (item.name) {
                job.phase="save";
                job.id=sdk.imports.file(e.value,{name:item.name});
            } else {
                if (typeof e.value!=="string" || /<!DOCTYPE|<!ENTITY/i.test(e.value)) {
                    fail("INVALID");
                    return;
                }
                var rows=tab==="dav" ? webdav(e.value,item.url) : opds(e.value,item.url);
                if (history.length>=6) history.shift();
                history.push(current);
                current={title:item.title,rows:rows,page:0};
                job=null;
            }
        } catch(err) { fail(err.code || "INVALID"); }
    }

    function back() {
        notice="";
        failed=null;
        if (job) {
            if (sdk.tasks.cancel(job.id)) job.phase="cancelling";
            return true;
        }
        if (!current) return false;
        current=history.length ? history.pop() : null;
        return true;
    }

    function sources() {
        if (tab==="dav") return dav ? [{title:"打开 WebDAV",detail:dav,url:dav}] : [];
        return [
            {title:"中文图书",detail:"古登堡计划 · 中文作品",url:catalog+"query=l.zh"},
            {title:"热门图书",detail:"按下载次数排序",url:catalog+"sort_order=downloads"},
            {title:"最近上架",detail:"按发布日期排序",url:catalog+"sort_order=release_date"}
        ];
    }

    function move(step) {
        if (!current || job) return;
        var page=current.page+step;
        if (page>=0 && page*perPage<current.rows.length) current.page=page;
    }

    return {
        onEvent:function(e) {
            if (e.type==="result" || e.type==="progress") finish(e);
            else if (e.type==="back") return back();
            else if (e.type==="swipe") {
                if (e.direction==="left" || e.direction==="up") move(1);
                if (e.direction==="right" || e.direction==="down") move(-1);
            } else if (e.type==="action") {
                if (e.id==="back") return back();
                if (job) return;
                if (e.id==="opds" || e.id==="dav") {
                    tab=e.id;
                    failed=null;
                    notice="";
                } else if (e.id==="prev") move(-1);
                else if (e.id==="next") move(1);
                else if (e.id==="retry" && failed) fetch(failed);
                else if (e.id.indexOf("row.")===0)
                    fetch((current ? current.rows : sources())[Number(e.id.slice(4))]);
            }
        },
        render:function() {
            var children=[],footer=[],pager,items=[],rows=current ? current.rows : sources();
            var page=current ? current.page : 0;
            if (job) {
                children.push(ui.emptyState({title:job.phase==="cancelling" ? "正在取消" :
                    job.phase==="connect" ? "正在连接" : job.entry.name ? "正在下载" : "正在读取目录",
                    detail:job.entry.title}));
                if (job.entry.name) children.push(ui.progress({label:"下载进度",value:job.value}));
                footer.push({id:"back",label:"取消",disabled:job.phase==="cancelling"});
            } else {
                if (!current) children.push(ui.tabs({selected:tab,items:[
                    {id:"opds",label:"OPDS"},{id:"dav",label:"WebDAV"}]}));
                if (notice) children.push(ui.text(notice,{style:"hint"}));
                if (!rows.length) children.push(ui.emptyState({title:current ? "没有可导入的图书" : "尚未配置 WebDAV",
                    detail:current ? "支持 EPUB 和 UTF-8 TXT" : "请在插件包中填写只读 HTTPS 目录"}));
                for (var i=page*perPage;i<rows.length && items.length<perPage;i++)
                    items.push({id:"row."+i,label:rows[i].title,detail:rows[i].detail});
                if (items.length) children.push(ui.list({items:items,rowHeight:100}));
                if (rows.length>perPage) pager=ui.pager({page:page+1,total:Math.ceil(rows.length/perPage),
                    prev:"prev",next:"next"});
                if (current) footer.push({id:"back",label:"返回上级"});
                if (failed) footer.push({id:"retry",label:"重试",primary:true});
            }
            return ui.page({title:current ? current.title : "网络书库",layout:"list",
                children:children,footer:footer,pager:pager});
        }
    };
}
