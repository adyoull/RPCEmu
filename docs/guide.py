from pathlib import Path
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.pagesizes import A4
from reportlab.pdfbase import pdfmetrics as pm
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.colors import HexColor
from reportlab.lib.styles import ParagraphStyle
from reportlab.platypus import Paragraph
from pypdf import PdfReader

import re,os
dest=Path(__file__).resolve().parent
pdf=dest/'RPCEmu-Setup-Guide.pdf'
for f,n in [('UI','segoeui'),('Bold','segoeuib'),('Code','consola')]:
    pm.registerFont(TTFont(f,str(Path(os.environ.get('RPCEMU_FONTS','C:/Windows/Fonts'))/(n+'.ttf'))))
pm.registerFontFamily('UI',normal='UI',bold='Bold')
w,h=A4
x=46
width=w-2*x
ink='#152F38'; teal='#00665B'; mid='#425E64'; pale='#EAF4F1'; rule='#C6DAD6'; gold='#EDAD3C'
c=Canvas(str(pdf),pagesize=A4,pageCompression=1)
c.setTitle('RPCEmu Setup Guide')
c.setAuthor('RISCOSbits')
c.setSubject('Setting up RPCEmu on RISC OS')
def lab(xx,top,s,size=11,font='UI',colour=ink,right=False):
    c.setFont(font,size);c.setFillColor(HexColor(colour))
    (c.drawRightString if right else c.drawString)(xx,h-top,s)
def box(xx,top,ww,hh,colour):
    c.setFillColor(HexColor(colour));c.rect(xx,h-top-hh,ww,hh,fill=1,stroke=0)
def text(y,s,xx=x,ww=width,sz=11.6,lead=16.8,colour=ink):
    p=Paragraph(s,ParagraphStyle('line',fontName='UI',fontSize=sz,leading=lead,textColor=HexColor(colour),splitLongWords=False))
    _,hh=p.wrap(ww,1000);p.drawOn(c,xx,h-y-hh)
    return y+hh
def header(num,subject,title,intro):
    c.bookmarkPage('p'+str(num))
    c.addOutlineEntry(title,'p'+str(num))
    box(x,36,5,13,gold)
    lab(x+12,47,'RISCOSbits',12,'Bold',ink)
    lab(w-x,47,'RPCEmu    /    '+subject,10,'Bold',teal,True)
    box(x,60,width,0.8,rule)
    lab(x,103,title,29,'Bold')
    return text(116,intro,sz=12.1,lead=17.5,colour=mid)+19
def finish(num,y):
    print('page',num,'last element',round(y))
    assert y<780
    box(x,790,width,0.8,rule)
    lab(x,810,'RPCEmu   /   Setup guide for RISC OS',9.4,'UI',mid)
    lab(w-x,810,str(num)+'   /   4',9.6,'Bold',teal,True)
    c.showPage()
def sub(y,s):
    lab(x,y+15,s,16,'Bold',teal)
    return y+24
def step(y,num,title,s):
    c.setFillColor(HexColor(teal));c.circle(x+11,h-y-11,10.5,stroke=0,fill=1)
    lab(x+11-pm.stringWidth(str(num),'Bold',10.6)/2,y+14.8,str(num),10.6,'Bold','#FFFFFF')
    lab(x+33,y+15,title,13,'Bold')
    return text(y+21,s,x+33,width-33)+14
def call(y,title,s):
    box(x,y,width,55,pale);box(x,y,3,55,teal)
    lab(x+14,y+20,title,11.6,'Bold',teal)
    yy=text(y+25,s,x+14,width-28,11.2,15.5)
    assert yy-y<50
    return y+55
def table(y,rows,col=145):
    for i,(a,b) in enumerate(rows):
        if i%2==0:box(x,y,width,27,pale)
        lab(x+10,y+17.9,a,11.2,'Bold',ink)
        lab(x+col,y+17.9,b,11.2,'UI',ink)
        assert pm.stringWidth(b,'UI',11.2)+col<width-5,b
        y+=27
    return y
y=header(1,'FIRST START','RPCEmu setup guide','The <b>host</b> is your Raspberry Pi running RISC OS. The <b>guest</b> is the Risc PC that runs inside the RPCEmu window.')
y=sub(y,'Before you start')
y=text(y,'Set the host desktop to 32 bpp. Use your own Risc PC ROM or download one using the host Internet connection. Downloads need the correct time on the host and its <b>AcornSSL</b> module.')+14
y=step(y,1,'Install the application','Extract <b>!RPCEmu</b> into a writable folder with a RISC OS archive tool. Close the archive and double-click the extracted application.')
y=step(y,2,'Create a machine','In <b>Choices</b>, open the <b>Machine</b> menu and choose <b>New...</b> Enter a short name such as <b>MyRPC</b>. Use up to ten letters, digits, underscores or hyphens.')
y=step(y,3,'Choose the ROM','For a local ROM, drag it onto <b>ROM</b> and click <b>New</b>. Leave the file in place. To download a ROM, click <b>Install OS 5...</b> and keep the stable release selected.')
y=text(y-6,'<b>Install HardDisc4</b> replaces the private HostFS drive with <b>!Boot</b> and applications. Untick it to keep existing files. Click <b>Install</b>, wait for 100% and click <b>Done</b>.',x+33,width-33)+12
y=step(y,4,'Choose the initial settings','Leave <b>HDD Image</b> blank. Tick <b>HostFS writes</b> if the guest needs to save changes. <b>Use NEON</b> and <b>Use multicore</b> are optional. See <a href="#p4" color="#00665B"><b>page 4</b></a> for multicore setup.')
for i,(a,b,d,e) in enumerate([('Processor','StrongARM','Refresh','50 Hz'),('RAM','32 MB','Speed','Timed'),('VRAM','2 MB','Network','Off')]):
    if i%2==0:box(x+33,y,width-33,25,pale)
    for delta,s in [(43,a),(140,b),(285,d),(375,e)]:
        lab(x+delta,y+16.8,s,11.1,'Bold' if s in (a,d) else 'UI')
    y+=25
y=step(y+12,5,'Start the guest','Click <b>Save</b>, then <b>Start</b>. At a star prompt, type <b>Desktop</b> and press <b>Return</b>. If needed, open the guest HostFS drive and run <b>!Boot</b>.')
y=call(y,'Switch between desktops','Click in the guest to capture the mouse and keyboard. Press <b>Ctrl+End</b> to release them.')
finish(1,y)

y=header(2,'EVERYDAY USE','Files and controls','Shift-double-click <b>!RPCEmu</b> on the host to find the folders for both guest drives.')
y=sub(y,'Private files and shared applications')
y=table(y,[('HostFS','!RPCEmu.Machines.MyRPC.HostFS'),('Shared','!RPCEmu.Shared')])
y=text(y+10,'<b>HostFS</b> is private to each machine. Replace <b>MyRPC</b> with your machine name. For <b>Default</b>, use the HostFS folder directly inside !RPCEmu.')+8
y=text(y,'To rename the drive, tick <b>HostFS writes</b> before starting the guest. Choose <b>Name disc</b> from its iconbar menu, type a name and press <b>Return</b>. The host folder stays in place.')+8
y=text(y,'Copy applications to <b>!RPCEmu.Shared</b> for all machines. Changes affect every machine. Untick <b>Shared Drive</b> and click <b>Save</b> before starting to hide the icon and make <b>HostFS::Shared.$</b> read-only.')+14

y=sub(y,'Attach a disc image')
y=text(y,'<b>Hard disc.</b> Drop a copy of a raw ADFS image onto <b>HDD Image</b>. Tick <b>Read only</b> to protect it. Keep the image outside both drives.')+8
y=text(y,'<b>Data CD.</b> Before starting, drop an ISO image onto <b>CD-ROM</b> and click <b>Save</b>. Open the CD icon in the guest. Use <b>Eject</b> in Choices to remove the disc.')+14
y=sub(y,'Set the window and pointer')
y=table(y,[('1:1 pixels','Resize the window when the guest changes screen mode.'),('Fit window','Scale the picture to the current window.'),('Capture - hide host','Show only the guest pointer while input is captured.'),('Ctrl+End','Return the mouse and keyboard to the host.'),('Alt+F','Switch between a window and full screen.')])
y=text(y+12,'For a second display, extend the host desktop with <b>ScreenExt</b>. Leave the iconbar on the primary screen, choose <b>HDMI1 (auto)</b> in RPCEmu and press <b>Alt+F</b> in the guest.')+14
y=call(y,'Switch machines or finish','Shut down the guest. Choose <b>Stop</b> to return to <b>Choices</b> or <b>Quit</b> to exit RPCEmu.')
finish(2,y)

y=header(3,'OPTIONAL NETWORKING','Connect to the network','Check that the host can open a website. Both drives work with networking off.')
y=sub(y,'Enable NAT on the host')
y=text(y,'In RPCEmu <b>Choices</b>, set <b>Network</b> to <b>NAT</b>. Note the IP address shown. Click <b>Save</b> and <b>Start</b>. RPCEmu supplies the EtherRPCEm driver.')+17
y=sub(y,'Configure the guest')
y=text(y,'In the guest, open <b>!Boot</b>, enable Internet and select the <b>EtherRPCEm</b> interface. The interface name is <b>rpcem0</b>, ending in the digit zero.')+11
y=text(y,'<b>Automatic setup.</b> If the guest offers DHCP, choose it, save the settings and restart the guest if prompted. Open a website in the guest to check the connection.')+11
y=text(y,'<b>Manual setup.</b> If DHCP is unavailable, enter these values in the Internet settings on the guest. Save the settings so they take effect each time the guest starts.')+10
y=table(y,[('IP address','Use the address shown in RPCEmu Choices.'),('Netmask','255.192.0.0'),('Default gateway','100.64.0.1'),('DNS resolver','100.64.0.2')])
y=sub(y+20,'Try the settings for one session')
y=text(y,'With <b>!Internet</b> loaded, press <b>F12</b> in the guest. Replace <b>100.96.148.92</b> with the IP from Choices. Skip the last line if the correct route already exists.')+10
box(x,y,width,76,ink)
for i,cmd in enumerate(['IfConfig rpcem0 inet 100.96.148.92 netmask 255.192.0.0','Set Inet$Resolvers 100.64.0.2','/Inet:bin.route -e add default 100.64.0.1']):
    lab(x+13,y+20+i*19,cmd,11.3,'Code','#FFFFFF')
y=text(y+89,'Type <b>Ping 100.64.0.1</b> to check the gateway. Press <b>Escape</b> to stop, then <b>Return</b> on an empty line to return to the desktop.')+14
y=call(y,'If the browser cannot find a site','At the guest prompt, type <b>Show Inet$Resolvers</b>. Check that it lists <b>100.64.0.2</b>.')
finish(3,y)
y=header(4,'OPTIONAL MULTICORE','Set up multicore on the Pi','Install Andrew Youll\'s <b>MultiWorkerCores (MWC)</b> once on the host. Each machine can then use a second core without any changes to the guest.')
y=sub(y,'Install MWC on the host')
y=text(y,'If MWC is already loaded, skip to step 4. Only run one multicore module at a time.')+15
y=step(y,1,'Download MWC','Download the release ZIP below. Use a RISC OS archive tool to open the <b>MWC</b> folder.')
url='https://github.com/adyoull/riscos-mwc/releases'
y-=1
lab(x+33,y,url,11.6,'Bold',teal)
url_w=pm.stringWidth(url,'Bold',11.6)
box(x+33,y+2,url_w,0.6,teal)
c.linkURL(url,(x+33,h-y-4,x+33+url_w,h-y+13),relative=0)
y+=21
y=step(y,2,'Copy these two items to the startup disc','<b>$</b> is the root of the disc. Shift-double-click <b>!Boot</b> to open it.')
y=table(y-4,[('Copy this item','Into this folder'),('!Cores','$.Utilities'),('PreDesk-MWC','$.!Boot.Choices.Boot.PreDesk')],col=175)
y=text(y+9,'Keep <b>!Cores</b> intact. The startup file looks for <b>$.Utilities.!Cores.LoadMWC</b>.')+14
y=step(y,3,'Restart the Pi','MWC loads at startup. Open <b>!Cores</b> in <b>Utilities</b> to see the available cores.')
y=sub(y+3,'Enable multicore in RPCEmu')
y=step(y,4,'Choose a machine','In <b>Choices</b>, select the machine and tick <b>Use multicore</b>. Click <b>Save</b>, then <b>Start</b>. Repeat for any other machines you want to run on a second core.')
y=step(y,5,'Check the window title','<b>MWC core</b> followed by a number shows which core is running the guest. If MWC is missing or no worker is available, RPCEmu starts on <b>Core 0</b> automatically.')
y=call(y,'To use a single core','Before starting the guest, untick <b>Use multicore</b> for that machine and click <b>Save</b>.')
finish(4,y)
c.save()
reader=PdfReader(pdf)
assert len(reader.pages)==4
plain='\n'.join(p.extract_text() for p in reader.pages)
assert not re.search(r'(?i)wimp ?slot|192 MB|select 5|5i2|4\.02|3\.71|4\.39|5\.30|6\.16|\b2\.0\.0|version|riscbench|benchmark|check performance|upgrade|recovery|high.resolution|results|RPC ?402|compare|comparison|MHz|Ext200|Pi4Kit|Test\.',plain)
for term in ['Install OS 5...', 'Install HardDisc4', 'Name disc', 'CD-ROM', '$.Utilities.!Cores.LoadMWC','$.!Boot.Choices.Boot.PreDesk','PreDesk-MWC','MWC core','Use multicore','Use NEON','Core 0','HostFS::Shared.$','!RPCEmu.Shared','Shared Drive','!RPCEmu.Machines.MyRPC.HostFS','Ctrl+End','100.64.0.2','Alt+F','Show Inet$Resolvers','IfConfig rpcem0 inet 100.96.148.92 netmask 255.192.0.0']:
    assert term in ' '.join(plain.split()),term
assert plain.isascii(), ascii([c for c in plain if not c.isascii()])
assert any(a.get_object().get('/A',{}).get('/URI')==url for a in reader.pages[3]['/Annots'])
assert any('/Dest' in a.get_object() for a in reader.pages[0]['/Annots'])
print('Text checks passed',len(plain.split()),'words')

