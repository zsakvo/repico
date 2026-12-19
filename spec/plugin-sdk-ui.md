# 小纸 Pico 插件界面

在 `createApp(sdk)` 中取 `var ui=sdk.ui`。每次 `render()` 返回一棵树。页面、分页、弹窗和开关的状态由应用保存，界面变化后宿主只重画发生变化的矩形。宿主保留状态栏和返回键，插件不能写入这一区域。所有文字使用常规字重。

```js
function createApp(sdk) {
    var ui=sdk.ui, page=1, show=false, active=false;
    return {
        onEvent:function(e) {
            if (e.type==="back" && show) { show=false; return true; }
            if (e.type!=="action") return;
            if (e.id==="next") page++;
            if (e.id==="prev") page--;
            if (e.id==="toggle") active=!active;
            if (e.id==="reset") show=true;
            if (e.id==="cancel") show=false;
            if (e.id==="ok") { show=false; active=false; page=1; }
        },
        render:function() {
            var spec={
                layout:"list", title:"阅读计划",
                children:[
                    ui.switch({id:"toggle",label:"启用计划",checked:active}),
                    ui.list({items:page===1 ? [{title:"晨读",detail:"20 分钟"}] : [{title:"晚读"}]})
                ],
                pager:ui.pager({page:page,total:2,prev:"prev",next:"next"}),
                footer:[ui.button("reset","重置")]
            };
            if (show) spec.overlay=ui.confirm({
                title:"重置计划",message:"将关闭计划并返回第一页",
                cancel:ui.button("cancel","取消"),confirm:ui.button("ok","重置",{primary:true})
            });
            return ui.page(spec);
        }
    };
}
```

## 版面和交互

竖屏 684 × 1216 像素，左上角为原点，矩形不含右边与下边。宿主保留 y=0 至 159。正文从 (40,176) 开始，宽 604。子节点按声明顺序布局，不根据标签或应用 ID 判断用途。`layout` 默认 `plain`，`list` 将普通按钮显示为 96 像素列表行，`hero` 将首个普通文字节点放在 420 像素高的图标介绍区。

| 区域 | 规则 |
|---|---|
| children | 必填数组。无操作区时高 1020，有 footer 时可用 900，有 pager 时可用 808 |
| pager | 固定 y=990，高 76。页码从 1 开始，末页禁用下一页，首页禁用上一页。应用负责截取当前页数据和响应事件 |
| footer | 固定 y=1090，高 76。可放 1 至 3 个按钮，按数组顺序等宽排列，间隙无动作 |
| overlay | 同时最多一个对话框或底部面板。背景不接受点击和滑动。点左上角返回与侧键均发送 back |

点按操作产生 `{type:"action",id:"…"}`。中键返回系统，侧键触发 `back`，应用处理后返回 `true`。按下和释放必须命中同一目标。新操作区域在屏幕提交成功后才接受点按。请用稳定且可区分的 ID，并将确认写入和删除放在第二步操作中。

## 阅读类组件

- `text(value,{style:"frontispiece"})` 绘制日出与书页的插图和居中标题，固定高 444。
- `tabs({style:"compact",title,items,selected})` 左侧显示说明，右侧是两个等宽选项。固定高 72。
- `list({style:"books",items,rowHeight:112})` 支持图书标题、作者（detail）、封面句柄（image）和整数百分比（progress 为 0 至 100，缺省不展示）。行高至少 96。用 `feature` 展示大图书目与进度线，行高 144 至 160，默认 160。
- `list({style:"chapters",items})` 把 detail 排在右侧，章节项可用 `current:true` 标出当前位置。
- `grid({style:"books",columns:2,items})` 每格显示封面、label 和 detail。最多三列，行高 220 至 400，默认 320。缺图时使用书名生成灰阶封面。真实书封使用和 image 网格相同的预览句柄。

## 组件

| 构造方法 | 参数约定和尺寸 |
|---|---|
| `text(value, options)` | 默认高 56。可设 `height` 为 50 至 500，`style` 可选 `title`、`subtitle`、`metric`、`hint` |
| `button(id,label,options)` | 高 76。可指定 `primary:true` 或 `disabled:true` |
| `list({items,rowHeight})` | 列表项含 `title`、可选 `detail`、`id`、`disabled`。行高 64 至 160，默认 96 |
| `tabs({items,selected})` | 1 至 5 个 `{id,label}`。selected 是当前 ID，高 72 |
| `progress({value,label})` | value 为 0 至 1 的比例，高 80 |
| `switch({id,label,checked})` | checked 是布尔值，高 80。点按发送 action，由应用改变 checked |
| `emptyState({title,detail})` | 图标、居中标题与说明，高 260 |
| `image(handle)`、`qr(text)` | 图片句柄高 224，二维码高 400，二维码文本为 1 至 512 个 UTF-8 字节，不能含零字节 |
| `grid({columns,items,style,rowHeight})` | 1 至 12 列。每格可设 label、id、image、selected、marked、win、disabled。默认行高 76，超过 6 列时为 54 |
| `touchpad({columns,rows,prefix,marked,rowHeight})` | 默认行高 88。格子按行从零编号，marked 为已触及的编号数组。动作 ID 是前缀与编号拼接，默认前缀为 `touch.` |
| `dialog({title,message,buttons})` | 居中对话框，含 1 或 2 个按钮。确认框 `confirm({title,message,cancel,confirm})` 接收两个按钮节点 |
| `sheet({title,items})` | 1 至 9 个列表项，行高 96。将面板放入 overlay，每项用自己的操作 ID |

网格样式可指定 `board`（54）、`tiles`（140）、`directions`（60）、`image`（224）或 `palette`（每格用 shade 指定 0 至 15 灰阶）。行高可设 50 至 400，图片行至少 112。棋盘用 ＋、●、○ 表示交叉点、黑子、白子。加载图片前就指定 image 样式，可避免同一页面内下载进度引发布局移动。

每屏除标题栏外最多 160 个绘制节点，网格和列表按项计，分页器计 3 项，遮罩和面板也计入预算。字符串总计 32 KiB，操作 ID、标签或详情、图片句柄分别最多 80、1024、128 个 UTF-8 字节。内容超出限额时应分页，超高视图会被拒绝。标签按单行绘制，请将附加说明写入 detail。
