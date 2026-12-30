#!/usr/bin/env python3
# Runs WiiU4Wii on two emulators at once: ironic executes armboot.bin (Starlet),
# Dolphin executes ppcboot.elf (Broadway). They share RAM and the IPC mailbox
# through files in run/<name>/bridge. See README.md in this folder.
#   DOLPHIN=.../dolphin-emu-nogui IRONIC=.../ironic-tui SDIMG=sd.raw [USB=usb.raw] [MMU=True] \
#   ./run.py <name> <seconds> '6:PRESS A;6.3:RELEASE A;17:shot title' [display]
# MMU=True is needed for swap. SD_FAULT=n / USB_FAULT=n make every n-th transfer fail.
import os,sys,time,subprocess,shutil,signal
S=os.path.dirname(os.path.abspath(__file__));W=os.path.dirname(os.path.dirname(S))
name,dur,script=sys.argv[1],float(sys.argv[2]),sys.argv[3]   # script: "t:cmd;t:cmd"  cmd=PRESS A / SET MAIN 0.5 0.5 / shot NAME
disp=sys.argv[4] if len(sys.argv)>4 else '90'
U=os.path.abspath(f'run/{name}');shutil.rmtree(U,ignore_errors=True)
for d in('Config','Pipes','Load','Logs'):os.makedirs(f'{U}/{d}')
B=f'{U}/bridge';os.makedirs(B)
E=os.environ.get
if E('SD','1')!='0': shutil.copy(E('SDIMG','sd.raw'),f'{U}/sd.raw')
if E('USB'): shutil.copy(E('USB'),f'{U}/usb.raw')
PB=E('PPC',f'{W}/ppcboot.elf')
for i in('sd','usb'):
  if os.path.exists(f'{U}/{i}.raw') and not (i=='usb' and E('SD','1')!='0'):
    subprocess.run(['mmd','-D','s','-i',f'{U}/{i}.raw','::/bootmii'],stderr=subprocess.DEVNULL,stdout=subprocess.DEVNULL)
    subprocess.run(['mcopy','-o','-i',f'{U}/{i}.raw',PB,'::/bootmii/ppcboot.elf'],check=True)
shutil.copy(f'{S}/park.dol',f'{U}/boot.dol')
os.mkfifo(f'{U}/Pipes/p1')
open(f'{U}/Config/Dolphin.ini','w').write(f'''[Core]
GFXBackend = OGL
CPUThread = True
SyncGPU = True
SIDevice0 = 6
WiiSDCard = False
MMU = {E('MMU','False')}
WiiSDCardAllowWrites = True
DSPHLE = True
EmulationSpeed = 1.0
[General]
X = 1
[Interface]
ConfirmStop = False
OnScreenDisplayMessages = False
UsePanicHandlers = False
[Display]
RenderToMain = False
Fullscreen = False
RenderWindowWidth = 1280
RenderWindowHeight = 720
[Input]
BackgroundInput = True
[Analytics]
PermissionAsked = True
Enabled = False
[Movie]
[DSP]
Backend = No Audio Output
DumpAudio = False
DumpAudioSilent = True
''')
open(f'{U}/Config/GFX.ini','w').write('[Settings]\nAspectRatio = 1\nInternalResolution = 1\nShaderCompilationMode = 0\n[Hacks]\nEFBToTextureEnable = True\n')
open(f'{U}/Config/Logger.ini','w').write('[Options]\nVerbosity = 3\nWriteToFile = True\nWriteToConsole = False\n[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\nMASTER = True\nPowerPC = True\n')
g='[GCPad1]\nDevice = Pipe/0/p1\n'
for b in 'ABXYZ':g+=f'Buttons/{b} = `Button {b}`\n'
g+='Buttons/Start = `Button START`\n'
for d in('Up','Down','Left','Right'):g+=f'D-Pad/{d} = `Button D_{d.upper()}`\n'
for n,a in(('Main Stick','MAIN'),('C-Stick','C')):
  g+=f'{n}/Up = `Axis {a} Y +`\n{n}/Down = `Axis {a} Y -`\n{n}/Left = `Axis {a} X -`\n{n}/Right = `Axis {a} X +`\n'
open(f'{U}/Config/GCPadNew.ini','w').write(g)
env=dict(os.environ,DISPLAY=':'+disp,LIBGL_ALWAYS_SOFTWARE='1',QT_QPA_PLATFORM='xcb')
x=subprocess.Popen(['Xvfb',':'+disp,'-screen','0','1280x720x24'],stderr=subprocess.DEVNULL);time.sleep(1)
env['WII_BRIDGE']=B
p=subprocess.Popen([os.environ['DOLPHIN'],'-p','x11','-u',U,'-e',f'{U}/boot.dol'],env=env,stdout=open(f'{U}/out','w'),stderr=subprocess.STDOUT)
ae=dict(os.environ,WII_BRIDGE=B)
if os.path.exists(f'{U}/sd.raw'): ae['SD_IMAGE']=f'{U}/sd.raw'
if os.path.exists(f'{U}/usb.raw'): ae['USB_IMAGE']=f'{U}/usb.raw'
a=subprocess.Popen([os.environ['IRONIC'],'interp',E('ARM',f'{W}/starlet/armboot-debug.bin')],env=ae,cwd=U,stdout=open(f'{U}/arm.log','w'),stderr=subprocess.STDOUT)
t0=time.time();fd=None
for _ in range(60):
  w=subprocess.run(['xdotool','search','--onlyvisible','--name','Dolphin'],env=env,capture_output=True,text=True).stdout.split()
  if w: break
  time.sleep(.25)
time.sleep(1)
for i in w: subprocess.run(['xdotool','windowmove',i,'0','0','windowsize',i,'1280','720'],env=env)
def pipe(c):
  global fd
  if fd is None: fd=os.open(f'{U}/Pipes/p1',os.O_RDWR|os.O_NONBLOCK)
  os.write(fd,(c+'\n').encode())
pipe('SET MAIN 0.5 0.5');pipe('SET C 0.5 0.5')
def dead():
  try: b=open(f'{U}/Logs/dolphin.log','rb').read()
  except OSError: return False
  return b'Invalid ' in b or b'Exception (' in b or (b'exited with' in b and not E('RELOAD')) or p.poll() is not None
for it in script.split(';'):
  t,c=it.split(':',1)
  while time.time()-t0<float(t) and not dead(): time.sleep(.1)
  if dead(): dur=0;subprocess.run(['import','-window','root',f'{U}/fault.png'],env=env);break
  if c.startswith('shot'): subprocess.run(['import','-window','root',f'{U}/{c.split()[1]}.png'],env=env)
  else: pipe(c)
while time.time()-t0<dur and not dead(): time.sleep(.2)
p.terminate();a.terminate()
time.sleep(1);p.kill();x.terminate()
os.system(f"cat {U}/Logs/dolphin.log | grep -a -v '^$\\|probably' | sed 's/Core.HW.EXI.EXI_DeviceIPL.cpp:306 N.OSREPORT.: //' | cut -c1-200 | awk '/Invalid|Unable/&&n++>4{{next}}{{print}}' | tail -{os.environ.get('N','40')}")

os.system(f"grep -aE 'ARM.|panick|undefined|injected|USB|SD ' {U}/arm.log | tail -{os.environ.get('AN','14')} | cut -c1-160")
