function createApp(sdk) {
    var u=sdk.ui,task=0,mode=1,msg="",names=["系统锁屏","月历","本周阅读"];
    function event(e) {
        if(e.type==="back") return false;
        if(e.type==="result" && e.taskId===task) {
            task=0;
            msg=e.ok ? (e.value?"已保存，下次锁屏时生效":"已保存，密码锁屏优先显示"):"保存失败，请检查存储卡";
        } else if(!task && e.type==="action") {
            msg="";
            if(e.id==="apply") {
                try {task=sdk.standby.apply(mode);} catch(err) {msg="无法应用，请重试";}
            } else if(e.id==="system") mode=0;
            else if(e.id==="month") mode=1;
            else if(e.id==="week") mode=2;
        }
        return true;
    }
    function render() {
        var items=[{id:"month",title:"月历",detail:"日期、农历和当月日历"},
            {id:"week",title:"本周阅读",detail:"按天查看阅读时长"},
            {id:"system",title:"系统锁屏",detail:"使用设置中选择的样式"}];
        items[mode===0?2:mode-1].title+="    ·    已选";
        return u.page({layout:"plain",title:"静态锁屏",children:[
            u.text("锁屏后保留画面，无需定时唤醒",{style:"hint"}),
            u.list({items:items,rowHeight:120}),
            u.text("启用密码时，阅读信息将隐藏",{style:"hint"}),
            u.text(msg,{style:"hint"})],
            footer:[u.button("apply","应用"+names[mode],{primary:true,disabled:!!task})]});
    }
    return {onEvent:event,render:render};
}
