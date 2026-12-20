from pathlib import Path
from copy import deepcopy
import json,zipfile,html,csv
from PIL import Image,ImageDraw,ImageFont
from docx import Document
from docx.text.paragraph import Paragraph
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Inches,Pt
from lxml import etree

ROOT=Path(__file__).resolve().parent
P=ROOT/'performance'
S=ROOT/'LitheOS 项目设计报告 创新贡献强化修订版.docx'
O=ROOT/'LitheOS 项目设计报告 性能分析深化版.docx'
a=json.loads((P/'performance_audit.json').read_text(encoding='utf-8'))
fontpath='C:/Windows/Fonts/arial.ttf'
def chart(stem,title,labels,series,maxval,subtitle):
    W,H=1600,850; im=Image.new('RGB',(W,H),'white');draw=ImageDraw.Draw(im)
    svg=[f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}"><rect width="100%" height="100%" fill="white"/>']
    def text(x,y,s,size=26,fill='#203044'):
        draw.text((x,y),s,font=ImageFont.truetype(fontpath,size),fill=fill)
        svg.append(f'<text x="{x}" y="{y+size}" fill="{fill}" font-size="{size}" font-family="Arial,sans-serif">{html.escape(s)}</text>')
    def rect(x,y,w,h,col):
        draw.rectangle((x,y,x+w,y+h),fill=col);svg.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{col}"/>')
    text(95,35,title,40);text(95,100,subtitle,23)
    left,top,bottom,right=110,190,650,1510
    for v in range(0,maxval+1,maxval//5):
        y=bottom-(bottom-top)*v/maxval
        rect(left,y,right-left,1,'#d8dee5');text(35,y-15,str(v),23)
    n=len(labels);step=(right-left)/n;bw=min(130,step*.7/len(series))
    colors=['#2878a0','#d98c38','#729c51','#9a6ea6','#558c8c']
    for j,(name,values) in enumerate(series):
        for i,v in enumerate(values):
            x=left+step*(i+.5)+(j-len(series)/2)*bw
            h=(bottom-top)*v/maxval;rect(x,bottom-h,bw*.85,h,colors[j]);text(x+3,bottom-h-35,str(v),25)
        xx=110+j*270;rect(xx,750,24,24,colors[j]);text(xx+35,744,name,25)
    for i,label in enumerate(labels):text(left+step*(i+.5)-len(label)*7,675,label,26)
    text(95,805,'Successful 512-byte WRITE_OK events; normal captures only; historical b411 (12 captures).',21)
    im.save(P/(stem+'.png'));svg.append('</svg>');(P/(stem+'.svg')).write_text('\n'.join(svg),encoding='utf-8')

chart('fig_9_6_total','Normal-path block writes: log versus no-log',['log','no-log'],[('Successful writes',[256,77])],300,'Same base image, kernel and workload pairs; 6 scenarios; one capture per scenario and policy.')
chart('fig_9_6_components','Observed composition of 179 additional writes',['Payload','Descriptor','Commit','Log clear'],[('Additional writes',[77,34,34,34])],100,'Home installation is 77 writes in both policies and cancels out of this difference.')
names=['mkdir','create','append','overwrite','unlink','reuse']
rows={ (r['scenario'],r['mode']):r for r in a['rows'] }
chart('fig_9_6_scenarios','Normal-path block writes by workload',names,[('log',[rows[n,'log']['writes'] for n in names]),('no-log',[rows[n,'no-log']['writes'] for n in names])],200,'Whole scenario counts include setup; reuse is create + initial write + 20 one-byte appends.')

d=Document(S);original=Document(S)
start=next(p for p in d.paragraphs if p.text=='9.6 性能测试与写入开销')._p
end=next(p for p in d.paragraphs if p.text.startswith('9.7 '))._p
sample=next(p for p in d.paragraphs if p.text.startswith('以 b411 归档中的 metrics.csv'))
sub=next(p for p in d.paragraphs if p.text=='9.6.1 统计方法')
table_sample=d.tables[12]
old=[];el=start.getnext()
while el is not end:
    nxt=el.getnext();old.append(deepcopy(el));el.getparent().remove(el);el=nxt
added=[]
def para(text,heading=False):
    el=OxmlElement('w:p');end.addprevious(el);p=Paragraph(el,d._body);s=sub if heading else sample
    if s._p.pPr is not None:el.append(deepcopy(s._p.pPr))
    p.style=s.style;p.paragraph_format.page_break_before=False;p.paragraph_format.keep_with_next=heading
    r=p.add_run(text)
    if s.runs and s.runs[0]._r.rPr is not None:r._r.insert(0,deepcopy(s.runs[0]._r.rPr))
    added.append(text);return p
def table(headers,data,widths=None):
    t=d.add_table(rows=1,cols=len(headers));t.style=table_sample.style
    if table_sample._tbl.tblPr is not None:
        t._tbl.remove(t._tbl.tblPr);t._tbl.insert(0,deepcopy(table_sample._tbl.tblPr))
    usable=d.sections[0].page_width-d.sections[0].left_margin-d.sections[0].right_margin
    weights=widths or [1]*len(headers);t.autofit=False
    for row,vals in [(t.rows[0],headers)]+[(t.add_row(),v) for v in data]:
        for i,(c,v) in enumerate(zip(row.cells,vals)):
            c.width=int(usable*weights[i]/sum(weights));c.text=str(v)
            for p in c.paragraphs:
                p.paragraph_format.keep_with_next=False
                for r in p.runs:
                    r.font.name='宋体';r.font.size=Pt(9)
                    r._element.get_or_add_rPr().rFonts.set(qn('w:eastAsia'),'宋体')
        # Keep each short row together, while allowing the table to split.
        row._tr.get_or_add_trPr().append(OxmlElement('w:cantSplit'))
    for i,c in enumerate(t.columns):c.width=int(usable*weights[i]/sum(weights))
    t.rows[0]._tr.get_or_add_trPr().append(OxmlElement('w:tblHeader'))
    end.addprevious(t._tbl)
    added.append(' | '.join(headers)+'\n'+'\n'.join(' | '.join(map(str,r)) for r in data));return t
def figure(stem,caption):
    p=para('');p.paragraph_format.keep_with_next=True;p.add_run().add_picture(str(P/(stem+'.png')),width=Inches(6.1))
    cp=para(caption);cp.paragraph_format.space_after=Pt(6)
    for r in cp.runs:r.font.size=Pt(9)

para('9.6.1 数据来源、版本与统计口径',True)
para('本节采用历史 b411 统一归档的同一组 12 份正常采集记录：六个场景各有 log、no-log 一次完整启动。重新逐条统计 trace.txt 中的 WRITE_OK，并与对应 metrics.json、manifest.json、complete.json 交叉核对；正常路径合计仍为 256 次与 77 次，差额 179 次，计数比 256/77＝3.3247（约 3.32）。这不是当前 main 上的新一轮性能实验，也不把较早 C 阶段得到的相同数字与 b411 重复累加。')
para('b411 原始归档 SHA256 为 b20e4064d77a9028d2470695d6a3d60c8491c7379a95db45626aa485534c6f05。固定源码组合由 sources.json 记录：A 663e14d08fb90a5fa0d6922ddd0ae687de03b81d、B 起点 559d64eb545607a619cd34ece36c2b31b3f4dd91、C 89c56483d1db38b0357ae68229cceaaa51e1287e，并附逐文件摘要；本轮已核对归档树中的全部清单条目。B 后续统一交付提交为 17ddf578dd2ff03064e4fd96e1ae6c6c1341d22d。trace 中的 559d64e 是保留的起点标签，不能单独代表统一版本，更不能代表最新 main。')
para('环境为 QEMU 6.2.0、virt、RV64 单 hart、128 MiB、OpenSBI v0.9、GCC 10.2.0、virtio-blk 与 cache=writethrough，模型为 model-ordered-512。12 份采集使用同一个 kernel.elf（SHA256：d02d849fbe73cc0d492eaace4ef077fa9ffb20ba82efcfa58d1d1875236e273b），基础空盘 SHA256 为 66c8b54dc0ff69bee9bb04e6c3a3dfbe86671691b41f4d4d62974d1fdb629daa。同场景的工作负载文件哈希一致，QEMU 参数在剔除输出路径和 fw_cfg 配置文件路径后相同；策略值分别为 log 与 no-log。两种模式均开启 trace。')
para('计数单位是经完成核验的成功 512 B 块写事件，不是提交请求、不同块地址数或物理介质写次数。同一块多次成功写入分别计数，属于实际写入而非重复样本；12 个 run_id/boot_id 组合无重复，write_index 连续且末尾计数一致。每场景从独立空盘副本开始，涵盖其准备操作，排除后续恢复启动。已按追踪内容重放校验终盘，且两策略的 home 写入块号与数据序列一致，正常终盘从第 20 块起逐字节相同。六组仅各运行一次，不提供运行间方差。')

para('9.6.2 块写总量与开销组成',True)
table(['写入类型／trace 阶段','日志模式','无日志模式','差额'],[
['日志描述符 LOG_DESC',34,'不适用（0）',34],['日志数据后像 LOG_PAYLOAD',77,'不适用（0）',77],['提交标记 LOG_COMMIT',34,'不适用（0）',34],['Home 安装／直接写回',77,77,0],['日志清理 LOG_CLEAR',34,'不适用（0）',34],['其余阶段写入事件',0,0,0],['合计',256,77,179]],[3,1,1.3,1])
para('表中类别直接取自 WRITE_OK.phase；Home 行分别对应 HOME_INSTALL 与 DIRECT_HOME。其余阶段（包括 NONE 与恢复阶段）在这 12 份正常采集中为零。“其他元数据更新”不是可再次相加的独立阶段：inode、位图和目录块等已包含在日志后像及 home 写回中。本轮没有按块语义进一步拆分这些类别，不能把“其余阶段为零”解释为没有元数据写入。')
para('34 个有修改并提交的日志事务共涉及 77 个事务内去重目标块，因此实测合计满足 256＝77（后像）＋77（home）＋3×34（描述符、提交、清理），对照为 77 次直接 home 写回，额外 179＝77＋3×34。该关系由本组 trace 统计得到，并与 kernel/journal.c 的 publish()、install()、journal_commit() 路径吻合；不是用代码推算代替测量。')
figure('fig_9_6_total','图 9-6A 正常路径成功块写次数。环境、内核与镜像见 9.6.1；六场景合计，log/no-log 各 6 次采集，不含恢复。')
figure('fig_9_6_components','图 9-6B 额外 179 次写入的实测组成。按 WRITE_OK.phase 互斥分类；Home 两侧均为 77 次，差额为零。')

para('9.6.3 不同工作负载与事务粒度',True)
data=[]
for n in names:
    l,r=rows[n,'log'],rows[n,'no-log'];delta=l['writes']-r['writes']
    data.append([n,l['logical_bytes'],l['commits'],l['writes'],r['writes'],delta,f"{l['writes']/r['writes']:.2f}"])
data.append(['合计',548,34,256,77,179,'3.32'])
table(['场景','逻辑字节','日志事务','日志写','直接写','差额','计数比'],data,[1.5,1,1,1,1,1,1])
para('场景由 tools/crash/scenarios.py 的 scenario() 定义：mkdir 仅建目录；create 是创建文件后写 3 B；append 是创建后写 511 B，再追加 2 B；overwrite 是创建并写 3 B，再覆盖为 3 B；unlink 包括创建、写 3 B 和删除。它们是完整场景计数，不是单次文件调用的净成本。rename 没有独立样本；也没有可单独比较的“多用户操作合并为一次事务”性能样本，不能由当前表推导其收益。')
para('reuse 的实际工作负载是创建文件、初写 3 B，再执行 20 次各 1 B 的追加，共写 23 B，不能仅凭名称把它解释成删除后块分配复用实验。它提交 22 个事务，home 写回 45 次，额外成本为 45＋3×22＝111 次，占 179 次增量的 62.01%；其中三类逐事务固定写就有 66 次。这说明当前小粒度修改会重复承担提交和清理成本，不能据此宣称已经实现批量提交优化。')
para('在本实现正常且非空的提交路径，含 n 个不同目标块的一次事务需要 2n＋3 次写回，对应直接模式的 n 次；事务内 journal_log() 对同块重复修改去重，跨事务则重新记录。较小事务中固定 3 次开销占比较高；较大事务的计数比趋向 2，但受日志容量、调用边界和失败语义约束。这是代码路径解释，不是另一组扩展负载的实测曲线，也不表示可以不改变语义地任意合并调用。')
para('字节放大还应与计数比区分。append 的 513 B 对应 27 与 9 次块写，按“成功块写数×512÷用户 write 成功返回字节之和”计算分别为 26.95 与 8.98，而两策略的计数比是 3.00。逻辑字节包括准备阶段写入及后来被覆盖或删除的数据；548 B 是六场景逻辑写入总量而非最终有效载荷。mkdir 分母为零，不定义字节放大。')
figure('fig_9_6_scenarios','图 9-6C 六个完整工作负载的成功块写次数。每场景每策略一次；准备操作计入，rename 与批量多操作事务未单独测量。')

para('9.6.4 恢复期间的写入成本',True)
para('恢复组仍单独取同一 b411 report/cases.csv，按样本路径是否含独立 second 目录区分，未加到正常路径的 256 次中。以下均为恢复写入次数，不是恢复时间或真实故障频率。')
table(['恢复组别','样本数','零写入样本','恢复写合计','平均每例写次数'],[['日志首次恢复',262,151,375,'1.43'],['恢复再次中断',637,262,1317,'2.07']],[2,1,1.2,1.3,1.4])
para('每个首次恢复样本若写 W 次，会产生 0～W 共 W＋1 个二次切点，因此 375＋262＝637。两组均值由切点枚举分布决定，不能理解为对同一恢复事件重复计时得到的均值；写入较多的父样本会产生更多二次样本。该表保留既有结论，不用 1.43 与 2.07 比较恢复速度。')

para('9.6.5 日志机制的性能开销与可靠性收益分析',True)
para('先把后像与描述符写入日志，再发布提交标记，使 home 安装途中中断后仍可凭完整日志重新安装；全部 home 完成后清除提交标记，才允许复用日志。publish() 与 install() 之间的模型屏障维持上述次序。全量校验后安装可在日志损坏时先拒绝恢复，降低尚未发现后续损坏就提前覆盖 home 的风险；安装仍为顺序块写，不是多块物理原子写入。')
para('对本组负载，代价是正常路径增加 179 次成功块写（相对直接模式增加 232.47%，总数为其 3.32 倍）；收益则由同一归档的故障验证支持：日志首次恢复 262/262、二次中断恢复 637/637 通过，无日志 61/83 通过、22 例结构失败。它说明在所测有序成功写前缀下，额外日志写入支撑了可验证的恢复结果；不能据此计算现实故障概率，也不能把多 179 次写与避免多少次实际硬件事故等量换算。')
para('块写次数只描述 I/O 工作量。执行时间还受到读取、缓存命中、CPU 校验和复制、串口追踪、调度、宿主机和存储延迟影响；同步顺序、批处理能力和设备缓存也会改变时间关系。因此 3.32 倍写入不等于 3.32 倍执行时间，不能直接推导 IOPS、吞吐量、平均或尾延迟，更不能换算物理闪存磨损。以上可靠性结论仅覆盖 RV64 单 hart、model-ordered-512 的有序原子块模型，未验证真实硬件 FLUSH、撕裂写、多 hart 或持久化乱序。')

para('9.6.6 测量边界与可复现入口',True)
table(['指标','当前证据与边界'],[
['正常成功块写／事务数','已测：12 份正常 trace，可按场景和阶段统计；每策略每场景仅一次。'],
['块读取次数','本组证据未提供完整读事件或读计数，尚未测量。'],
['正常运行时间／吞吐量／IOPS','尚未测量；正常采集没有可用于此目的的规范化重复计时。'],
['文件调用平均、最大与尾延迟','尚未测量；OP 事件不带可用于耗时计算的时间戳。'],
['日志提交耗时／纯恢复耗时','尚未测量；事务与恢复事件缺少相应计时边界。'],
['测试框架单例墙钟时间','cases.csv 有 ms，但含镜像复制、QEMU 启停、终盘校验、fsck 和哈希等，不是内核恢复延迟。'],
['内存占用／峰值／空间开销','尚未测量；QEMU 配置 128 MiB 不等于内核实占内存。'],
['真实设备延迟／物理写放大','未测量；512 B 成功请求不能代表介质内部写入。']],[1.7,4])
para('复核入口为归档 matrix/<场景>/<log或no-log>/<场景>/capture/ 中的 trace.txt、metrics.json、manifest.json 与 complete.json；正常数据由 tree/tools/crash/capture.py、core.py 的 metrics() 生成。原文所称 metrics.csv 在本次收到的 b411 report 目录中不存在，已改为这些可核实原件；report/cases.csv 仅用于恢复样本统计。本次配套 analyze_performance.py 只读重算原始记录，输出分类 CSV、校验摘要和来源哈希，不启动 QEMU、不改内核或测试数据；图表由同一份统计结果生成。')
para('如需补测耗时，应另建实验批次并固定源码组合及摘要、QEMU/宿主机配置、基础盘和负载，区分启动总时长、操作与提交、恢复边界；预先规定重复次数，保存逐次日志并报告均值、标准差和极值。本轮未新增这类实验，也不以已有框架 ms 填充尚未测量的性能指标。')

d.save(O)
# Preserve all original body blocks outside 9.6, and untouched binary assets.
def outside(doc):
    elems=list(doc.element.body);s=next(i for i,e in enumerate(elems) if ''.join(e.itertext()).startswith('9.6 性能测试'))
    e=next(i for i,e in enumerate(elems[s+1:],s+1) if ''.join(e.itertext()).startswith('9.7 '))
    return [etree.tostring(el) for el in elems[:s+1]+elems[e:]]
assert outside(original)==outside(Document(O))
with zipfile.ZipFile(S) as z,zipfile.ZipFile(O) as nz:
    keep={n:z.read(n) for n in z.namelist() if n.startswith(('word/media/','word/header','word/footer'))}
    parts=[(info,keep.get(info.filename,nz.read(info.filename))) for info in nz.infolist()]
with zipfile.ZipFile(O,'w') as z:
    for info,data in parts:z.writestr(info,data)
before='\n'.join(''.join(el.itertext()) for el in old)
notes='''# 性能分析深化：来源、口径与修改对照

仅重写第9.6节；保留创新贡献强化版其他章节的技术结论，未运行新的内核实验、未修改源码及原始数据。

## 主要修改前后对照

|位置|修改前|修改后|
|---|---|---|
|9.6.1|称 metrics.csv 为正常计数来源|纠正为12份 capture 的 trace.txt/metrics.json；补充固定组合、内核与基础盘摘要、环境及单次采集限制|
|9.6.2|侧重 append 字节放大|增加实际 phase 分类表及总量和组成图；将字节放大解释移至场景分析|
|9.6.3|恢复次数统计|增加六场景、事务数、开销分解及 reuse 真实操作定义；恢复统计保留为9.6.4|
|9.6.4|简述取舍|扩展为9.6.5可靠性权衡、9.6.6测量边界；不由计数推导时间|

## 核对结果及证据文件

本轮输入目录为历史归档解出的 `b411-build`。`sources.json` 的逐文件摘要已对归档 `tree` 全部核验，12份采集的工作负载、基础镜像、内核、环境和参数逐对核对，trace 用归档原版 core.parse()/validate_ops() 检查协议及完成边界，并以 verify_disk() 重放比对终盘。另检查 capture metrics 与重新计算完全一致，complete 中的 trace/manifest/final 摘要一致。两模式home写入的块号及字节序列完全一致；正常终盘从块20起相同。

输入源文件的实际 SHA256、环境和12个采集的逐文件摘要见 performance_audit.json。分类计数见 performance_counts.csv。图9-6A/B/C的 PNG 与 SVG 使用相同数据；无新增内核性能实验。`analyze_performance.py` 是新增只读复核脚本，而不是改写旧测试脚本。

运行方式（解压原始归档，定位 b411-build；脚本只写 --out）：

```sh
python -B analyze_performance.py --archive /path/to/b411-build --out /new/performance-output
```

### 版本与数据分离

本次256/77数字用b411原始trace重新建立证据，不把C旧阶段实验当成b411原始日志。C早期记录从89cecb0加补丁形成，报告同样数字，但版本不同；本次不合并统计。b411的trace保留559d64e起点标签，以sources.json的组合及文件摘要为准，不能当作当前main的性能。统一B交付17ddf578与b411审计的关系沿用已有source-comparison.json；没有声称最新提交重跑。

### 数据来源纠正

实际 report 目录含 cases.csv、comparison.csv、comparison.html、summary.json，不含原文所说的 metrics.csv。正常计数来自各 capture/metrics.json 与 trace；恢复计数来自 report/cases.csv。256和77只各计6份正常启动，恢复375/1317不相加。重复块地址照实际成功写次数计数，不去重成地址数。

### 代码与定义

- 归档 tree/tools/crash/scenarios.py::scenario()：定义六组/probe操作，reuse为初写后20次1字节追加，没有rename场景。
- tree/tools/crash/capture.py：复制基础镜像、采集、核对操作、重放验证终盘并写metrics.json。
- tree/tools/crash/core.py::parse()/metrics()/verify_disk()：成功写/逻辑字节/事务数及字节重放口径。
- tree/kernel/journal.c::journal_log()/publish()/install()/journal_commit()：同事务目标去重、后像与描述符、提交、home及清理写；直接模式保留事务组织而跳过日志区。
- tree/tools/crash/batch.py::sample()：duration_ms包含准备输入、启动、验证、fsck及哈希，不是纯恢复耗时。
- 仓库 docs/evidence/ABC/A_ABC_FINAL_AUDIT/B411_INDEPENDENT_AUDIT/summary.json：历史982例独立审计结论。这里重读该结论，不称重新运行982例。

## 尚未测量或不能确认

正常运行耗时、平均/最大/尾部文件操作延迟、提交耗时、纯恢复耗时、吞吐量、IOPS、峰值实占内存、完整块读取次数及物理设备写放大均未由本组实验测得。报告的128MiB是虚拟机配置，不是实占内存。框架已有ms只用于测试执行预算：首次262例均值1110.06ms、样本标准差586.20ms、范围288–3122ms；二次637例均值1137.35ms、标准差424.35ms、范围352–3271ms。它们不是同一恢复操作的重复测量，未作为内核性能对比图使用。

同场景每策略仅1次采集，无法报告运行间波动；无rename及多操作合一事务的独立性能组；元数据语义类别未进一步拆分。日志模式正常trace有34个TX_COMMITTED，直接模式没有该事件，但仍有34个TX_BEGIN，不能据此说直接模式无事务组织。

本地可读的是已解压原始目录；未在本轮重新读取完整压缩包以计算压缩包SHA，引用既有独立审计记录的 b20e4064…；本轮生成的每个来源文件摘要另列于JSON中。
'''
(P/'性能分析_来源口径与修改对照.md').write_text(notes+'\n## 修改前第9.6节文本快照\n\n'+before+'\n\n## 修改后文本与表格快照\n\n'+'\n\n'.join(added),encoding='utf-8')
print(O)
print('Scope: outside section 9.6 unchanged; old media/header/footer preserved; 3 figures added.')
