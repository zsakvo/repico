function createApp(sdk) {
    var u=sdk.ui, mode="days", page=0, task=0, data=null, msg="", chunk=0;
    function request() {
        data=null; msg=""; chunk=0;
        try {task=mode==="days"?sdk.reading.days():sdk.reading.excerpts(page);}
        catch(e) {msg="读取失败，请重试";}
    }
    function event(e) {
        if(e.type==="result" && e.taskId===task) {
            task=0;
            if(e.ok) data=e.value;
            else msg="无法读取，请检查存储卡";
            return true;
        }
        if(e.type==="back") return false;
        if(task) return true;
        var a=e.type==="swipe" ? (e.direction==="left"?"next":"prev"):e.id;
        if(a==="more") {chunk++;return true;}
        if(a==="first") {chunk=0;return true;}
        if(a==="days" || a==="notes"){mode=a;page=0;}
        else if(a==="prev" && page) page--;
        else if(a==="next" && data && page+1<(mode==="days"?4:data.count)) page++;
        else if(a!=="retry") return true;
        request();
        return true;
    }
    function dateLabel(day) {
        var year=1970,month=0,days;
        for(;;year++) {
            var leap=year%4===0 && (year%100!==0 || year%400===0);
            if(day<(leap?366:365)) break;
            day-=leap?366:365;
        }
        days=[31,leap?29:28,31,30,31,30,31,31,30,31,30,31];
        while(day>=days[month]) day-=days[month++];
        return (month+1)+"月"+(day+1)+"日";
    }
    function duration(n) {
        return n<60 ? n+" 秒":Math.floor(n/60)+" 分钟";
    }
    function render() {
        var a=[u.tabs({selected:mode,items:[{id:"days",label:"阅读日历"},{id:"notes",label:"摘录"}]})];
        var p={layout:"plain",title:"阅读手记",children:a},total=0,i;
        if(!data) {
            a.push(u.text(msg||"正在读取",{style:"hint"}));
            if(msg) p.footer=[u.button("retry","重试")];
        } else if(mode==="days") {
            if(!data.today) {
                a.push(u.emptyState({title:"请先设置日期和时间"}));
                return u.page(p);
            }
            var sum=0,active=0,items=[],days=["一","二","三","四","五","六","日"];
            var weekday=(data.today+3)%7, oldest=weekday+21+page*28;
            for(i=0;i<7;i++) items.push({label:days[i]});
            for(i=oldest;i>oldest-28;i--) {
                var n=data.seconds[i]||0;
                sum+=n;
                if(n) active++;
                items.push({label:i<0||i>=93?"":n?String(Math.max(1,Math.floor(n/60))):"·",selected:!!n});
            }
            a.push(u.text(duration(sum),{style:"metric",height:95}));
            a.push(u.text("阅读 "+active+" 天     连续 "+data.streak+" 天",{style:"hint"}));
            a.push(u.grid({columns:7,items:items,rowHeight:80}));
            a.push(u.text(dateLabel(data.today-Math.min(92,oldest))+" 至 "+dateLabel(data.today-Math.max(0,oldest-27))+"    ·    分钟",{style:"hint"}));
            a.push(u.text("仅保留最近 93 天的记录",{style:"hint"}));
            total=4;
        } else if(!data.count) a.push(u.emptyState({title:"还没有摘录",detail:"长按正文，选择保存摘录"}));
        else {
            a.push(u.text(data.title,{style:"title",height:84}));
            a.push(u.text("第 "+(data.chapter+1)+" 章",{style:"hint"}));
            var lines=[],start=0,text=data.text;
            while(start<text.length) {
                var end=Math.min(text.length,start+16);
                if(end<text.length && text.charCodeAt(end-1)>=55296 && text.charCodeAt(end-1)<=56319) end--;
                lines.push(text.slice(start,end));start=end;
            }
            for(i=chunk*9;i<Math.min(lines.length,chunk*9+9);i++) a.push(u.text(lines[i]));
            if(lines.length>9) p.footer=[(chunk+1)*9<lines.length?u.button("more","继续阅读"):u.button("first","回到开头")];
            total=data.count;
        }
        if(total>1) p.pager=u.pager({page:page+1,total:total,prev:"prev",next:"next"});
        return u.page(p);
    }
    return {onStart:request,onEvent:event,render:render};
}
