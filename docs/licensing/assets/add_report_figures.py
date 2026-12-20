from pathlib import Path
import math,json
from PIL import Image,ImageDraw,ImageFont
from docx import Document
from docx.shared import Inches,Pt
from docx.oxml import OxmlElement
from docx.text.paragraph import Paragraph
from docx.enum.text import WD_ALIGN_PARAGRAPH

ROOT=Path(__file__).resolve().parent
ASSETS=ROOT/'figures_v18'
ASSETS.mkdir(exist_ok=True)
S=2
FONT='C:/Windows/Fonts/msyh.ttc'
BOLD='C:/Windows/Fonts/msyhbd.ttc'
INK='#19344b'; BLUE='#eaf1f8'; GREEN='#eaf4f0'; RED='#f9eded'; GRAY='#536a7c'

class Chart:
    def __init__(self,w,h):
        self.w=w;self.h=h
        self.im=Image.new('RGB',(w*S,h*S),'white');self.d=ImageDraw.Draw(self.im)
    def text(self,x,y,t,size=22,bold=False,color=INK,center=False):
        f=ImageFont.truetype(BOLD if bold else FONT,size*S)
        self.d.text((x*S,y*S),t,font=f,fill=color,anchor='ma' if center else 'la',spacing=6*S)
    def box(self,x,y,w,h,title,sub='',fill=BLUE):
        self.d.rounded_rectangle((x*S,y*S,(x+w)*S,(y+h)*S),radius=10*S,fill=fill,outline='#a9bdcd',width=S)
        self.text(x+w/2,y+14,title,22,True,center=True)
        for i,line in enumerate(sub.split('\n')):
            if line:self.text(x+w/2,y+49+i*27,line,18,center=True,color=GRAY)
    def arrow(self,pts,label=None,at=None,color=GRAY):
        self.d.line([(x*S,y*S) for x,y in pts],fill=color,width=2*S)
        (x0,y0),(x,y)=pts[-2:];a=math.atan2(y-y0,x-x0);l=10
        self.d.polygon([(x*S,y*S),((x-l*math.cos(a-.45))*S,(y-l*math.sin(a-.45))*S),((x-l*math.cos(a+.45))*S,(y-l*math.sin(a+.45))*S)],fill=color)
        if label:self.text(*(at or pts[0]),label,17,color=color)
    def save(self,name):
        p=ASSETS/(name+'.png');self.im.save(p,dpi=(300,300));return p

figures=[]
def done(c,name,caption,anchor=None,table=None):
    figures.append({'path':c.save(name),'caption':caption,'anchor':anchor,'table':table})

c=Chart(1100,460)
steps=[('可定位启动','关闭中断 / gp / BSS\n串口与 panic'),('可管理内存','物理页 → Sv39\n用户复制与回滚'),('可运行进程','Trap / 用户返回\n接入 B 调度'),('可解释存储','块设备 / DMA\n接入 C 挂载'),('可审计恢复','事务与写轨迹\n切点 / 独立 fsck')]
for i,(t,sub) in enumerate(steps):
    x=10+i*220;c.box(x,35,200,125,t,sub)
    if i<4:c.arrow([(x+200,95),(x+218,95)])
for i,t in enumerate(['执行到达可观察','资源与权限可检查','切栈与回收可验证','用户到磁盘可运行','终盘与来源可复核']):
    c.text(110+i*220,190,t,18,center=True)
c.box(45,260,1010,110,'阶段门槛：先建立不变量，再扩大集成范围','独立机制测试 → 真实 A/B 接入 → Shell 双启动 → 原始恢复证据审计',GREEN)
c.text(550,405,'单阶段 PASS 不自动代表下一层已完成；历史用例不重复累计。',19,center=True)
done(c,'01-development','图 1　内核搭建思路与阶段验收路径',table=1)

c=Chart(1100,670)
c.box(60,20,980,90,'用户态功能','INIT / Shell / 磁盘命令 / 用户探针')
c.arrow([(550,110),(550,140)],'ecall',(575,111))
c.box(60,145,980,90,'B：进程与系统调用','调度 / Fork-Exec-Wait / FD / 管道核心 / 参数验证')
c.arrow([(250,235),(250,270)]);c.arrow([(800,235),(800,270)])
c.box(30,275,440,120,'A：架构与内存基础','Trap / SBI timer / UART / Sv39\n物理页 / 用户复制 / ELF 装载')
c.box(550,275,520,120,'C：文件系统与对象','Console / 文件与目录 / inode\n缓存 / Journal / 挂载恢复')
c.arrow([(800,395),(800,430)])
c.box(550,435,520,95,'A：同步块设备','自有 DMA 缓冲 / 完成核验 / 成功写计数')
c.arrow([(800,530),(800,560)])
c.box(550,565,520,80,'V1 磁盘镜像','512 B 块 / model-ordered-512',GREEN)
c.box(30,440,440,185,'宿主实验与独立检查','B：采集、前缀重建、重启工具\nA：字节重放、fsck 与证据审计\nC：事务语义与提供端复核',GREEN)
c.arrow([(550,480),(480,480)])
done(c,'02-architecture','图 2　总体设计模块与跨层调用关系',table=3)

c=Chart(1100,530)
c.box(365,15,370,75,'LitheOS 功能模块','')
for x,t,sub in [(20,'执行与资源','进程生命周期 / RR 调度\n用户隔离 / 堆 / ELF'),(390,'交互与文件','UART / Shell / 命令\nFD / 管道 / 文件目录'),(760,'可靠性与验证','重做日志 / 挂载恢复\n事件 / 切点 / fsck')]:
    c.arrow([(550,90),(550,120),(x+160,120),(x+160,150)])
    c.box(x,155,320,130,t,sub)
c.box(70,350,960,95,'边界一致性贯穿全部模块','用户范围检查 / 所有权与引用 / 睡眠锁 / 失败回滚 / 固定版本',GREEN)
c.text(550,485,'支持范围：固定 QEMU virt、单 hart；不承诺多核或真实硬件 FLUSH。',18,center=True)
done(c,'03-functions','图 3　功能模块划分与共同约束',anchor='2.2 一次文件写入的跨层过程')

c=Chart(1100,820)
for y,t,sub in [(15,'OpenSBI → 汇编入口','关闭中断 / gp / 清 BSS / 启动栈'),(150,'基础运行环境','物理页 / 内核页表 / Trap 与必要 MMIO'),(285,'读取配置并执行一次门控','运行身份 → 策略分发 → 块设备与缓存 → fs_mount')]:
    c.box(80,y,740,100,t,sub)
    if y<285:c.arrow([(450,y+100),(450,y+130)])
c.box(860,285,210,100,'配置或恢复失败','结束启动\n不发布 INIT',RED)
c.arrow([(820,335),(855,335)],'失败',(825,300),color='#9a5050')
c.arrow([(450,385),(450,420)])
c.box(80,425,740,100,'挂载完成：是否 recovery-only？','C 内部恢复一次；外部不重复 replay')
c.arrow([(820,475),(950,475),(950,565)],'是',(850,440))
c.box(835,570,245,100,'结束恢复启动','保留恢复观察点',GREEN)
c.arrow([(450,525),(450,560)],'否',(470,530))
c.box(80,565,740,100,'发布 INIT → 安装运行期块锁适配','安装失败仍停止；成功后进入调度与用户执行')
c.arrow([(450,665),(450,700)])
c.box(80,705,740,80,'正常 / workload 用户态路径','',GREEN)
done(c,'04-boot','图 4　总体启动门控与恢复分支',anchor='3.2 Trap、定时器与上下文切换')

c=Chart(1100,625)
c.box(20,25,300,120,'物理页池','4 KiB / 清零分配\n所有权 / 计数 / 释放检测')
c.arrow([(320,85),(375,85)])
c.box(380,25,335,120,'三级 Sv39 页表','按需分配中间表\n权限 / 重复映射检查')
c.arrow([(715,85),(770,85)])
c.box(775,25,305,120,'地址空间对象','私有用户页与 trapframe\n共享 trampoline 代码')
c.arrow([(930,145),(930,205),(550,205),(550,245)])
c.box(170,250,760,110,'构造与验证完整后，交 B 绑定或 Exec 提交','ELF 代码/数据 + 堆 + 4 页用户栈 + guard',GREEN)
c.arrow([(170,305),(65,305),(65,430)])
c.box(20,435,480,115,'失败：只撤销本轮私有资源','释放新增页 / 页表 / 未发布对象\n原映射与原 break 保持',RED)
c.arrow([(930,305),(1025,305),(1025,430)])
c.box(580,435,500,115,'安全退出：解除引用后销毁','不在活动空间上释放\n共享 trampoline 只解除、不释放')
c.text(550,585,'copyin/out：完整非空范围预检 → 按页复制；调用者保证映射稳定。',19,center=True)
done(c,'05-memory','图 6　内存模块构造、发布与回收关系',anchor='4.5 用户复制、堆与深复制的边界推导')

c=Chart(1100,590)
c.box(345,15,410,80,'U 态执行','用户寄存器与用户页表')
c.arrow([(550,95),(550,125)])
c.box(230,130,640,95,'A：保存完整现场并切入内核','trampoline / trapframe / 内核栈')
for x,t,sub in [(15,'用户 ecall','epc + 4\nB：系统调用分派'),(390,'timer 中断','A：重装定时器\nB：记账与安全位置调度'),(765,'UART / 用户异常','A：接收中断 / cause 分流\nB：唤醒或 proc_fault')]:
    c.arrow([(550,225),(550,250),(x+160,250),(x+160,280)])
    c.box(x,285,320,115,t,sub)
    c.arrow([(x+160,400),(x+160,430),(550,430)])
c.arrow([(550,430),(550,455)])
c.box(230,460,640,95,'A：恢复当前进程并 sret','重建可信 kernel_* / 检查页表与栈 / 返回 U 态',GREEN)
done(c,'06-trap','图 5　用户陷入、事件分派与返回流程',anchor='4 内存管理与 ELF 加载')

c=Chart(1100,680)
for y,t,sub in [(15,'进程调用 → 上下文检查与请求互斥','拒绝 IRQ / 自旋锁上下文 / 递归；单请求在途'),(145,'复制到驱动页并发布 VirtIO 请求','请求头 → 512 B 数据 → 状态；fence 后通知设备'),(275,'同步轮询 → 核验完成','used index / 描述符 ID / 状态 / 长度')]:
    c.box(60,y,780,95,t,sub)
    if y<275:c.arrow([(450,y+95),(450,y+125)])
c.arrow([(840,322),(965,322),(965,425)],'不确定错误',(855,275),color='#9a5050')
c.box(855,430,230,115,'超时 / 异常完成','停服并保留 DMA 页\n不承诺磁盘未改变',RED)
c.arrow([(450,370),(450,415)],'验证成功',(470,377))
c.box(60,420,780,95,'写：计数 + 可选事件；读：复制回调用者','成功写计数独立于 trace，会话结束不清零',GREEN)
c.arrow([(450,515),(450,550)])
c.box(60,555,780,90,'释放请求互斥，恢复调用者中断状态','驱动不保留调用者缓冲指针')
done(c,'07-block','图 8　同步块请求与 DMA 失败保护流程',anchor='8.5 事件编码、独立计数与存储模型的观测边界')

c=Chart(1100,490)
for i,(t,sub) in enumerate([('准备','后像 + 描述符'),('提交','写提交记录'),('安装','后像覆盖 home'),('清理','清零提交记录')]):
    x=20+i*275;c.box(x,30,245,105,t,sub)
    c.text(x+122,155,'模型屏障 '+str(i+1),18,center=True)
    if i<3:c.arrow([(x+245,82),(x+272,82)])
c.box(35,225,1030,115,'挂载恢复：读取提交 → 校验全部后像 → 安装 → 清理','空提交忽略残留；损坏日志零写入拒绝；恢复失败不发布 INIT',GREEN)
c.text(550,380,'先完整校验，再允许第一次 home 写入；恢复再次中断仍依据提交记录。',20,center=True)
c.text(550,430,'仅 model-ordered-512；顺序屏障不代表真实介质 FLUSH。',19,center=True,color='#8b5454')
done(c,'08-journal','图 7　日志提交顺序与挂载恢复',anchor='7.2 恢复判定')

c=Chart(1100,620)
for y,t,sub in [(20,'镜像格式与日志前置检查','长度 / 超级块 / CRC / 提交、描述符与后像'),(160,'结构检查','位图 / inode / 归属 / 重复块 / 目录树 / nlink'),(300,'可选语义检查','整体匹配一个 allowed_state；类型、长度与内容摘要')]:
    c.box(45,y,780,100,t,sub)
    if y<300:c.arrow([(435,y+100),(435,y+135)])
c.box(860,30,220,120,'待恢复或日志损坏','返回对应状态\n不修复、不继续误判',RED)
c.arrow([(825,70),(850,70)])
c.box(860,190,220,100,'结构失败','阻断语义检查',RED)
c.arrow([(825,210),(850,235)])
c.arrow([(435,400),(435,435)])
c.box(45,440,1035,100,'只读结果：结构状态 + 是否执行语义检查 + 匹配状态 + 错误位置','未传 --expect 不宣称内容正确；原始镜像与已有输出不覆盖',GREEN)
c.text(550,575,'A 独立按盘格式解码，不调用 C 的文件系统实现。',20,center=True)
done(c,'09-fsck','图 9　独立 fsck 的分层检查流程',anchor='9 验证方法与结果')

c=Chart(1100,570)
c.box(30,25,1035,90,'固定基础镜像 + 六场景 log / no-log 正常采集','OP / TX / 成功写快照 → 顺序、CRC、身份核验')
c.arrow([(550,115),(550,150)])
c.box(30,155,1035,90,'W 次成功写 → 构造 0…W 的 W+1 个前缀','每个切点独立镜像 → recovery-only → 轨迹重放与 fsck')
c.arrow([(320,245),(320,280)]);c.arrow([(815,245),(815,280)])
c.box(30,285,570,120,'日志父样本：恢复中再次取切点','按恢复写序列构造全部二次前缀\n终盘逐字节等于父完整恢复终盘',GREEN)
c.box(640,285,425,120,'无日志：保留结构失败反例','不能由通过比例推断\n真实设备故障概率',RED)
c.text(550,450,'首次日志 262/262；二次 637/637；无日志 61/83，另 22 个结构失败。',19,center=True)
c.text(550,505,'历史固定源码组合；不表示最新 main 重跑 982 例。',19,center=True)
done(c,'10-recovery-validation','图 10　恢复实验与再次中断的总体验证流程',anchor='9.3 b411 历史矩阵')

SOURCE=ROOT/'LitheOS 项目设计报告 V1.7 A模块设计与验证详述版.docx'
OUTPUT=ROOT/'LitheOS 项目设计报告 V1.8 图示增强版.docx'
d=Document(SOURCE)
original_tables=list(d.tables)
def insert_figure(element,fig):
    p_el=OxmlElement('w:p');element.addprevious(p_el);p=Paragraph(p_el,d._body)
    p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.keep_with_next=True
    p.paragraph_format.space_before=Pt(8);p.paragraph_format.space_after=Pt(4)
    p.add_run().add_picture(str(fig['path']),width=Inches(7.25))
    for e in p._p.xpath('.//wp:docPr'):e.set('descr',fig['caption'])
    e=OxmlElement('w:p');element.addprevious(e);caption=Paragraph(e,d._body)
    caption.alignment=WD_ALIGN_PARAGRAPH.CENTER;caption.paragraph_format.space_after=Pt(10)
    caption.add_run(fig['caption']).font.size=Pt(10)

# Figure captions 1/2 are renumbered, the old source tables removed only after inserting replacements.
for f in figures:
    if f['table'] is not None:
        element=original_tables[f['table']]._tbl
        insert_figure(element,f);element.getparent().remove(element)
    else:
        targets=[p for p in d.paragraphs if p.text==f['anchor']];assert len(targets)==1,f['anchor']
        insert_figure(targets[0]._p,f)
for p in d.paragraphs:
    if p.text.startswith('图 1 展示主要调用方向'):
        p.text=p.text.replace('图 1','图 2',1)
    if p.text.startswith('图 2 展示提交顺序'):
        p.text=p.text.replace('图 2','图 7',1)
    if p.text.startswith('图 3\u3000各组恢复样本通过比例'):
        p.text=p.text.replace('图 3','表中图示',1)
    for r in p.runs:
        if 'V1.7' in r.text:r.text=r.text.replace('V1.7','V1.8')
for table in d.tables:
    if table.cell(0,0).text=='图 2 · 顺序':
        cell=table.cell(0,0)
        cell.text='事务阶段'
d.save(OUTPUT)
check=Document(OUTPUT);assert len(check.inline_shapes)==10
assert len(check.tables)==25
(ROOT/'V1.8_图示清单.json').write_text(json.dumps([{'image':str(f['path']),'caption':f['caption']} for f in figures],ensure_ascii=False,indent=2),encoding='utf-8')
print(str(OUTPUT));print('10 embedded figures; two source ASCII tables replaced; other 25 tables retained.')
