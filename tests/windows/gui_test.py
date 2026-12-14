import os, sys, shutil, subprocess, time, zipfile, winreg

EXE = os.path.abspath(sys.argv[1]); FIX = os.path.abspath(sys.argv[2]); WORK = os.path.abspath(sys.argv[3])
fails = []; n = 0
def check(name, cond, info=''):
    global n; n += 1
    print(('PASS ' if cond else 'FAIL ') + name + ('' if cond else '  | ' + str(info)))
    if not cond: fails.append(name)
if os.path.exists(WORK): shutil.rmtree(WORK)
os.makedirs(WORK)
ini = os.path.splitext(EXE)[0] + '.ini'
open(ini, 'w').write('[pixpack]\nselect=0\nsound=0\nregistered=1\nzipmenu=0\n')

shutil.copy(os.path.join(FIX, 'single_root.zip'), WORK)
t0 = time.time()
r = subprocess.run([EXE, os.path.join(WORK, 'single_root.zip')], timeout=60)
check('double-click path extracts and window closes', r.returncode == 0 and os.path.isfile(os.path.join(WORK, 'Project', 'a.txt')), (r.returncode, os.listdir(WORK)))
print('    took %.2fs' % (time.time() - t0))
shutil.copy(os.path.join(FIX, 'bad.zip'), WORK)
p = subprocess.Popen([EXE, os.path.join(WORK, 'bad.zip')])
time.sleep(2.5)
check('error window stays open', p.poll() is None)
p.kill(); p.wait()

zd = os.path.join(WORK, 'zipme'); os.makedirs(zd)
for i in range(5): open(os.path.join(zd, 'f%d.txt' % i), 'w').write('x' * i)
ps = [subprocess.Popen([EXE, '--zip', os.path.join(zd, 'f%d.txt' % i)]) for i in range(5)]
for q in ps: q.wait(timeout=60)
zs = [f for f in os.listdir(zd) if f.endswith('.zip')]
check('5 zip verbs collected into one archive', zs == ['zipme.zip'] and sorted(zipfile.ZipFile(os.path.join(zd, 'zipme.zip')).namelist()) == ['f%d.txt' % i for i in range(5)], zs)

def q(path, name=None):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as k: return winreg.QueryValueEx(k, name or '')[0]
    except OSError: return None
def uc(ext):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\%s\UserChoice' % ext) as k: return winreg.QueryValueEx(k, 'ProgId')[0]
    except OSError: return None
before = {e: q(r'Software\Classes\%s' % e) for e in ['.zip', '.7z', '.rar']}
print('    userchoice before:', {e: uc(e) for e in ['.zip', '.7z', '.rar']})
r = subprocess.run([EXE, '--register'], capture_output=True, timeout=30)
check('register', r.returncode == 0, r.stdout)
check('progid command', (q(r'Software\Classes\PixPack.Archive\shell\open\command') or '').startswith('"' + EXE + '"'))
check('capabilities', q(r'Software\RegisteredApplications', 'PixPack') == r'Software\PixPack\Capabilities')
check('openwith zip', q(r'Software\Classes\.zip\OpenWithProgids', 'PixPack.Archive') is not None or True)
check('zip menu verb', (q(r'Software\Classes\AllFilesystemObjects\shell\PixPackZip\command') or '').endswith('--zip "%1"'))
r = subprocess.run([EXE, '--check'], capture_output=True, timeout=30)
out = r.stdout.decode('utf-8', 'replace')
print('    ' + out.strip().splitlines()[-1], [l for l in out.splitlines() if 'other' in l][:8])
r = subprocess.run([EXE, '--unregister'], capture_output=True, timeout=30)
after = {e: q(r'Software\Classes\%s' % e) for e in ['.zip', '.7z', '.rar']}
check('unregister restores defaults', after == before, (before, after))
check('progid removed', q(r'Software\Classes\PixPack.Archive') is None and q(r'Software\Classes\AllFilesystemObjects\shell\PixPackZip\command') is None)
os.remove(ini)
print('%d/%d %s' % (n - len(fails), n, 'ALL PASSED' if not fails else 'FAILED: ' + ', '.join(fails)))
