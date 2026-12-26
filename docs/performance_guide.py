"""Rebuild the standalone RPCEmu Best Performance Guide with ReportLab and pypdf."""
from pathlib import Path
import os
from reportlab.lib.pagesizes import A4
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.colors import HexColor
from reportlab.pdfbase import pdfmetrics as pm
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.styles import ParagraphStyle
from reportlab.platypus import Paragraph
from pypdf import PdfReader

root=Path(__file__).resolve().parent
out=root/'RPCEmu-Best-Performance-Guide.pdf'
for key,name in [('UI','segoeui'),('Bold','segoeuib')]:
    pm.registerFont(TTFont(key,str(Path(os.environ.get('RPCEMU_FONTS','C:/Windows/Fonts'))/(name+'.ttf'))))
pm.registerFontFamily('UI',normal='UI',bold='Bold')
W,H=A4
X=43
A=W-2*X
ink='#152F38'; teal='#00665B'; mid='#3B575E'; pale='#E7F3F0'
line='#C1D8D3'; gold='#EDAD3C'; light='#F3F7F6'; white='#FFFFFF'
c=Canvas(str(out),pagesize=A4,pageCompression=1,invariant=1)
c.setTitle('RPCEmu | Best Performance Guide')
c.setAuthor('RISCOSbits')
c.setSubject('Choosing speed, tuning and display settings for RPCEmu on RISC OS')
def bar(x,y,w,h,col):
    c.setFillColor(HexColor(col))
    c.rect(x,H-y-h,w,h,stroke=0,fill=1)
def label(x,y,s,sz=11,font='UI',col=ink,right=False):
    c.setFont(font,sz);c.setFillColor(HexColor(col))
    (c.drawRightString if right else c.drawString)(x,H-y,s)
def para(y,s,x=X,w=A,sz=11.3,lead=15.4,col=ink,measure=False):
    p=Paragraph(s,ParagraphStyle('body',fontName='UI',fontSize=sz,leading=lead,
                textColor=HexColor(col),splitLongWords=False,spaceAfter=0))
    _,h=p.wrap(w,900)
    if not measure:p.drawOn(c,x,H-y-h)
    return y+h
def head(n,topic,title,intro):
    c.bookmarkPage('p'+str(n));c.addOutlineEntry(title,'p'+str(n))
    bar(X,33,5,13,gold)
    label(X+12,44,'RISCOSbits',12,'Bold')
    label(W-X,44,'RPCEmu    /    '+topic,10,'Bold',teal,True)
    bar(X,56,A,.8,line)
    label(X,96,title,28,'Bold')
    return para(108,intro,sz=11.8,lead=16.5,col=mid)+17
def foot(n,y):
    print('Page',n,'content ends at',round(y,1))
    assert y<781
    bar(X,790,A,.8,line)
    label(X,809,'RPCEmu   /   Best Performance Guide',9.5,'UI',mid)
    label(W-X,809,f'{n}   /   3',9.6,'Bold',teal,True)
    c.showPage()
def sub(y,name):
    label(X,y+14,name,15,'Bold',teal)
    return y+23
def note(y,title,body):
    h=para(0,body,w=A-30,sz=11,lead=15,measure=True)+41
    bar(X,y,A,h,pale);bar(X,y,3,h,teal)
    label(X+15,y+20,title,11.8,'Bold',teal)
    para(y+27,body,X+15,A-30,11,15)
    return y+h
def table(y,widths,rows,sz=10.6,lead=14.2,pad=8):
    assert abs(sum(widths)-A)<.1
    for i,row in enumerate(rows):
        assert len(row)==len(widths)
        cells=[]
        for j,(s,w) in enumerate(zip(row,widths)):
            if not i or not j:s='<b>'+s+'</b>'
            style=dict(w=w-16,sz=sz if i else 10.2,lead=lead,
                       col=white if not i else ink if not j else mid)
            cells.append((s,style))
        height=max(para(0,s,measure=True,**sty) for s,sty in cells)+2*pad
        bar(X,y,A,height,ink if not i else light if not i%2 else white)
        x=X
        for w,(s,sty) in zip(widths,cells):
            para(y+pad,s,x=x+8,**sty)
            x+=w
        y+=height
        if i:bar(X,y-.45,A,.45,line)
    return y
def link(y,num,title):
    label(X,y,title,10.6,'Bold',teal)
    c.linkRect('',f'p{num}',(X,H-y-4,X+pm.stringWidth(title,'Bold',10.6),H-y+12),relative=0,thickness=0)

y=head(1,'RASPBERRY PI 4','Best Performance Guide',
       'Open <b>Choices</b> from the RPCEmu iconbar menu and select your <b>Machine</b>. Each machine remembers its own settings. Start with the row that best matches your work.')
y=note(y,'For everyday use',
       'Try <b>Native trial</b> with <b>Balanced</b> tuning, <b>30 Hz</b> refresh and Frame skip <b>Off</b>. Tick <b>Use NEON</b> if available. If the application behaves oddly, try <b>Unlimited</b> with the other settings unchanged.')
y=sub(y+18,'Choose a starting point')
y=table(y,[173,91,106,60,A-430],[
    ('What you are doing','Speed','Tuning','Refresh','Frame skip'),
    ('Desktop work and browsing','Native trial','Balanced','30 Hz','Off'),
    ('Compiling or processing files','Native trial','Maximum','15 Hz','Adaptive'),
    ('Drawing and scrolling','Native trial','Adaptive','50 Hz','Off'),
    ('Games that run too fast','Timed','Balanced','50 Hz','Off'),
    ('Guest in the background','Timed + idle','Desktop friendly','30 Hz','Adaptive'),
    ('CPU benchmark','Native trial','Maximum','30 Hz','Off'),
    ('App fails in Native trial','Unlimited','Balanced','30 Hz','Off'),
    ('Compatibility check','Timed','Balanced','30 Hz','Off')
],10.3,14,7)
y=sub(y+17,'When to use NEON and multicore')
y=para(y,'<b>Use NEON</b> speeds up supported graphics operations. Leave it on for ordinary work. Turn it off if you see drawing errors or want a simple compatibility test.')+8
y=para(y,'Tick <b>Use multicore</b> if MultiWorkerCores (MWC) is installed on the Pi and you want to use the host desktop while the guest is busy. Leave it off for a single-core CPU benchmark. For a compatibility check, leave both boxes off.')+16
y=note(y,'Keep your settings','Click <b>Save</b>, then <b>Start</b>. To change multicore later, shut down the guest and choose <b>Stop</b> from the host iconbar menu. Check <b>Speed</b> after switching machines. Each has its own settings.')
y+=24
link(y,2,'Page 2   /   Speed and tuning')
label(W-X,y,'Page 3   /   Display and quick checks',10.6,'Bold',teal,True)
c.linkRect('','p3',(W-X-201,H-y-4,W-X,H-y+12),relative=0,thickness=0)
foot(1,y)
y=head(2,'CPU AND HOST DESKTOP','Speed and tuning',
       '<b>Speed</b> controls how RPCEmu executes guest instructions. <b>Tuning</b> controls how often it gives the host desktop a turn when the guest runs on the main core.')
y=sub(y,'What each Speed setting does')
y=table(y,[119,A-119],[
 ('Speed','When to use it'),
 ('Native trial','For CPU-intensive work. RPCEmu translates frequently used blocks of guest ARM instructions into ARM code for the Pi. Other instructions use the interpreter. This mode is experimental.'),
 ('Unlimited','Runs the interpreter as fast as it can. Try this if Native trial causes problems. Only Native trial uses the recompiler.'),
 ('Timed','For older games and software that depends on a steady pace. The interpreter targets 20 million guest instruction slots per second. The Pi may deliver less under load.'),
 ('Timed + idle','For a guest that spends time waiting. It keeps the Timed pace and skips idle CPU work when the guest calls Portable_Idle. Devices keep ticking. A program that loops while waiting may see little benefit.')
],10.9,14.6,7)
y=sub(y+18,'How Tuning shares the main core')
y=table(y,[119,A-119],[
 ('Tuning','What changes on a single core'),
 ('Desktop friendly','Returns to the host frequently. Choose this if typing or dragging windows on the host feels sluggish.'),
 ('Balanced','A good starting point. Usually runs short bursts of guest work and allows a little longer after a delay.'),
 ('Adaptive','Allows longer bursts after delays and in full screen. Try this when a mixture of light and heavy work makes the guest feel uneven.'),
 ('Maximum','Allows the longest bursts on a quiet desktop. Use for sustained work when you can leave RPCEmu in the foreground. The host may feel less responsive.')
],10.9,14.6,7)
y=note(y+18,'What happens with multicore?','An active MWC worker runs the guest on its own schedule. In that case, changing Tuning has little effect. Leave <b>Balanced</b> selected for single-core fallback. Speed still applies in either mode.')
foot(2,y)

y=head(3,'DISPLAY AND DIAGNOSTICS','Display and quick checks',
       'Change one setting at a time and repeat the same task to judge the difference.')
y=sub(y,'Refresh and Frame skip')
y=para(y,'<b>Refresh</b> sets the guest display rate. Use <b>30 Hz</b> for daily work, <b>50 Hz</b> for smoother movement or <b>15 Hz</b> to reduce display work during a calculation.')+10
y=para(y,'<b>Frame skip</b> delays host redraws while guest timers and display events continue. Try it before lowering Refresh if a game depends on the display rate.')+11
y=table(y,[119,A-119],[
 ('Frame skip','What you see'),
 ('Off','Shows available changes promptly. Use for games and drawing.'),
 ('Adaptive','May combine updates when they arrive close together or the host is busy. Try this first if redrawing slows down other work.'),
 ('Every second','Normally shows one update per two guest frames. At 50 Hz, that works out to about 25 updates per second during continuous motion.'),
 ('Every third','Normally shows one update per three guest frames. Use this for heavy redraws when you can tolerate less fluid movement.')
],10.8,14.3,6.5)
y=para(y+8,'Input, changes in window size and long waits can bring a redraw forward.',sz=10.4,lead=14,col=mid)
y=sub(y+17,'Read the Inspector')
y=para(y,'Choose <b>Inspector...</b> on the host iconbar menu. Watch <b>Overview</b> during a busy task.')+7
y=table(y,[119,A-119],[
 ('Row','What to check'),
 ('Processor','Check the active Speed. For a CPU test, look for Native trial.'),
 ('Execution','M/s counts millions of guest instruction slots per second. The generated ARM percentage shows how much code ran natively. The other speed modes show Interpreter.'),
 ('Guest core','MWC core plus a number means a worker is active. Core 0 (fallback) means multicore was requested but the guest is running on the main core.'),
 ('Display','Shows resolution, emulated frame rate and NEON status. The frame rate includes unchanged frames and can exceed the visible update rate.')
],10.6,14,5)
y=note(y+14,'If the display still lags','Choose a smaller screen mode inside the guest. Shrinking a <b>Fit window</b> view still leaves RPCEmu processing the same number of guest pixels.')
foot(3,y)
c.save()
reader=PdfReader(out)
assert len(reader.pages)==3 and len(reader.outline)==3
assert len(reader.pages[0]['/Annots'])==2
body=' '.join(' '.join(page.extract_text().split()) for page in reader.pages)
for field in ('Native trial','Unlimited','Timed','Timed + idle','Desktop friendly','Balanced','Maximum','Adaptive','Off','Every second','Every third','15 Hz','30 Hz','50 Hz','Use multicore','Use NEON','Frame skip','Inspector...','Portable_Idle','Core 0 (fallback)'):
    assert field in body,field
assert all(ord(ch)<128 for ch in body)
