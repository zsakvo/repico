function createApp(sdk) {
    var ui=sdk.ui, current=1, dialog="", checked=false, chosen="", back=0;
    function handle(e) {
        if (e.type==="back") {
            if (dialog) dialog="";
            else back++;
            return true;
        }
        if (e.type!=="action") throw new Error("unexpected gesture");
        if (dialog && e.id!=="accept" && e.id!=="second" && e.id!=="reject")
            throw new Error("modal leaked input");
        if (e.id==="next") current++;
        else if (e.id==="prev") current--;
        else if (e.id==="dialog" || e.id==="sheet") dialog=e.id;
        else if (e.id==="toggle") checked=!checked;
        else if (e.id==="reject") dialog="";
        else if (e.id==="accept" || e.id==="second") {
            chosen=e.id;
            dialog="";
        } else throw new Error("stale action "+e.id);
    }
    function render() {
        var items=[];
        for (var i=0;i<(current===1?5:1);i++)
            items.push({title:"entry"+i,detail:"secondary",id:"unexpected"});
        var page={title:"controls",layout:"list",children:[
            ui.tabs({items:[{id:"tab1",label:"first"},{id:"tab2",label:"second"}],selected:"tab1"}),
            ui.switch({id:"toggle",label:"toggle "+checked,checked:checked}),
            ui.progress({value:current/2,label:"choice="+chosen+" back="+back}),
            ui.list({items:items,rowHeight:96})
        ],footer:[ui.button("dialog","confirm"),ui.button("sheet","more")],
          pager:ui.pager({page:current,total:2,prev:"prev",next:"next"})};
        if (dialog==="dialog")
            page.overlay=ui.confirm({title:"question",message:"details",cancel:ui.button("reject","no"),
                confirm:ui.button("accept","yes",{primary:true})});
        if (dialog==="sheet") page.overlay=ui.sheet({title:"options",items:[
            {title:"first",id:"unexpected"},{title:"second",id:"second"}]});
        return ui.page(page);
    }
    return {onEvent:handle,render:render};
}
