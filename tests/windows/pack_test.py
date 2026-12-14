import os, sys, shutil, subprocess, time

EXE = os.path.abspath(sys.argv[1])
FIX = os.path.abspath(sys.argv[2])
WORK = os.path.abspath(sys.argv[3])
fails = []; n = 0

def run(*args, env=None):
    e = dict(os.environ); e.update(env or {})
    r = subprocess.run([EXE] + list(args), capture_output=True, env=e, timeout=120)
    return r.returncode, r.stdout.decode('utf-8', 'replace')

def check(name, cond, info=''):
    global n; n += 1
    print(('PASS ' if cond else 'FAIL ') + name + ('' if cond else '  | ' + info))
    if not cond: fails.append(name)

def fresh(case, *files):
    d = os.path.join(WORK, case)
    if os.path.exists(d): shutil.rmtree(d)
    os.makedirs(d)
    for f in files: shutil.copy(os.path.join(FIX, f), d)
    return d

def tree(d):
    out = []
    for r, ds, fs in os.walk(d):
        for f in fs + ds: out.append(os.path.relpath(os.path.join(r, f), d).replace('\\', '/'))
    return sorted(out)

def ext(case, f, mode=None, env=None, extra=()):
    d = fresh(case, f, *extra)
    a = ['--x', os.path.join(d, f)] + ([str(mode)] if mode is not None else [])
    rc, out = run(*a, env=env)
    return d, rc, out

def rd(p): return open(p, 'rb').read()

d, rc, o = ext('single_root', 'single_root.zip', 0)
check('smart single root goes next to archive', rc == 0 and rd(os.path.join(d, 'Project', 'sub', 'b.txt')) == b'beta', o)
check('no temp leftovers', not [x for x in os.listdir(d) if x.startswith('.pixpack')], str(os.listdir(d)))
rc, o = run('--x', os.path.join(d, 'single_root.zip'), '0')
check('conflict gets (2)', rc == 0 and os.path.isfile(os.path.join(d, 'Project (2)', 'a.txt')), o + str(os.listdir(d)))
d, rc, o = ext('multi', 'multi.zip', 0)
check('smart multi into folder', rc == 0 and tree(os.path.join(d, 'multi')) == ['a.txt', 'b.txt', 'dir', 'dir/c.txt'], o + str(tree(d)))
d, rc, o = ext('single_file', 'single_file.zip', 0)
check('smart single file', rc == 0 and rd(os.path.join(d, 'readme.txt')) == b'hello', o)
d, rc, o = ext('mode_folder', 'single_root.zip', 1)
check('mode folder', rc == 0 and os.path.isfile(os.path.join(d, 'single_root', 'Project', 'a.txt')), o + str(tree(d)))
d, rc, o = ext('mode_here', 'multi.zip', 2)
check('mode here', rc == 0 and os.path.isfile(os.path.join(d, 'a.txt')) and os.path.isfile(os.path.join(d, 'dir', 'c.txt')), o + str(tree(d)))
d, rc, o = ext('utf8', 'utf8.zip', 0)
check('utf8 names', rc == 0 and rd(os.path.join(d, 'Документы', 'отчёт.txt')) == 'отчёт'.encode() and os.path.isfile(os.path.join(d, 'Документы', '中文.txt')), o + str(tree(d)))
d, rc, o = ext('cp866', 'cp866.zip', 0)
check('cp866 legacy names', rc == 0 and os.path.isfile(os.path.join(d, 'Папка1', 'Привет.txt')), o + str(tree(d)))
d, rc, o = ext('evil', 'evil.zip', 1)
t = tree(d)
check('traversal blocked', rc == 0 and not os.path.exists(os.path.join(WORK, 'evil.txt')) and not os.path.exists(os.path.join(WORK, 'evil2.txt')) and not os.path.exists(os.path.join(d, 'evil.txt')), o + str(t))
check('names sanitized', all(x in t for x in ['evil/ok.txt', 'evil/_con.txt', 'evil/bad_na_me.txt', 'evil/trail']), str(t))
d, rc, o = ext('linky', 'linky.tar.gz', 0)
check('symlink skipped', rc == 0 and tree(d) == ['linky', 'linky.tar.gz', 'linky/file.txt'], o + str(tree(d)))
for f in ['pkg.tar', 'pkg.tar.xz', 'pkg.tar.bz2', 'pkgz.tar.zst']:
    d, rc, o = ext('t_' + f.replace('.', '_'), f, 0)
    check('tar ' + f, rc == 0 and os.path.getsize(os.path.join(d, 'pkg', 'x.txt')) == 1000 and rd(os.path.join(d, 'pkg', 'y', 'z.txt')) == b'zzz', o + str(tree(d)))
d, rc, o = ext('gz1', 'notes.txt.gz', 0)
check('single .gz', rc == 0 and rd(os.path.join(d, 'notes.txt')) == b'gz single file\n' * 100, o + str(tree(d)))
d, rc, o = ext('xz1', 'data.bin.xz', 0)
check('single .xz', rc == 0 and rd(os.path.join(d, 'data.bin')) == b'\x01\x02' * 5000, o + str(tree(d)))
for f in ['lzma2.7z', 'bcj2.7z', 'old.rar', 'r5.rar']:
    d, rc, o = ext('f_' + f.replace('.', '_'), f, 0)
    check('format ' + f, rc == 0 and len(tree(d)) > 1, o + str(tree(d)))
d, rc, o = ext('split', 'split.7z.001', 0, extra=('split.7z.002',))
check('split 7z.001', rc == 0 and len(tree(d)) > 2, o + str(tree(d)))
d, rc, o = ext('mvrar', 'mv.part1.rar', 0, extra=tuple('mv.part%d.rar' % i for i in range(2, 7)))
check('multivolume rar', rc == 0 and len(tree(d)) > 6, o + str(tree(d)))
d, rc, o = ext('aes', 'aes.zip', 0, env={'PIXPACK_PASS': 'password'})
check('zip aes256 password', rc == 0 and len(tree(d)) > 1, o + str(tree(d)))
d, rc, o = ext('aes_wrong', 'aes.zip', 0, env={'PIXPACK_PASS': 'nope'})
check('zip aes wrong password fails clean', rc != 0 and tree(d) == ['aes.zip'], o + str(tree(d)))
d, rc, o = ext('zc', 'zipcrypto.zip', 0, env={'PIXPACK_PASS': '12345678'})
check('zipcrypto password', rc == 0 and len(tree(d)) > 1, o + str(tree(d)))
d, rc, o = ext('nopass', 'aes.zip', 0, env={'PIXPACK_PASS': ''})
check('no password fails clean', rc != 0 and tree(d) == ['aes.zip'], o + str(tree(d)))
d, rc, o = ext('enc7z', 'enc.7z', 0)
check('encrypted 7z clear error', rc != 0 and tree(d) == ['enc.7z'], o)
print('   ', o.strip())
d, rc, o = ext('enc5', 'enc5.rar', 0)
check('encrypted rar5 clear error', rc != 0 and tree(d) == ['enc5.rar'], o)
print('   ', o.strip())
d, rc, o = ext('bad', 'bad.zip', 0)
check('garbage rejected', rc != 0 and tree(d) == ['bad.zip'], o)
d, rc, o = ext('empty', 'empty.zip', 0)
check('empty archive', rc != 0 and tree(d) == ['empty.zip'], o)
t0 = time.time()
d, rc, o = ext('big', 'big.zip', 0)
check('big zip 44MB', rc == 0 and os.path.getsize(os.path.join(d, 'big', 'payload.bin')) == (44 << 20) and len(os.listdir(os.path.join(d, 'big', 'many'))) == 300, o)
print('    big took %.2fs' % (time.time() - t0), o.strip().splitlines()[0])

d = fresh('zip_roundtrip', 'multi.zip')
src = os.path.join(d, 'Мои файлы'); os.makedirs(os.path.join(src, 'вложено'))
open(os.path.join(src, 'один.txt'), 'w', encoding='utf-8').write('1')
open(os.path.join(src, 'вложено', 'два.txt'), 'w', encoding='utf-8').write('22')
rc, o = run('--z', src)
check('zip folder', rc == 0 and os.path.isfile(os.path.join(d, 'Мои файлы.zip')), o)
import zipfile
names = sorted(zipfile.ZipFile(os.path.join(d, 'Мои файлы.zip')).namelist())
check('zip names utf8', names == ['Мои файлы/', 'Мои файлы/вложено/', 'Мои файлы/вложено/два.txt', 'Мои файлы/один.txt'], str(names))
rc, o = run('--z', os.path.join(d, 'multi.zip'), os.path.join(src, 'один.txt'))
check('zip multiple auto-named', rc == 0 and os.path.isfile(os.path.join(d, 'zip_roundtrip.zip')), o + str(os.listdir(d)))
shutil.rmtree(src)
rc, o = run('--x', os.path.join(d, 'Мои файлы.zip'), '0')
check('zip roundtrip', rc == 0 and rd(os.path.join(d, 'Мои файлы', 'вложено', 'два.txt')) == b'22', o)

d = fresh('pack')
for nm in ['report_jan.pdf', 'report_feb.pdf', 'report_mar.pdf']: open(os.path.join(d, nm), 'w').write(nm)
os.makedirs(os.path.join(d, 'Отпуск', 'sub')); open(os.path.join(d, 'Отпуск', 'sub', 'x.txt'), 'w').write('x')
open(os.path.join(d, 'a.jpg'), 'w').write('a'); open(os.path.join(d, 'notes.txt'), 'w').write('n')
def an(*ps): return run('--autoname', *[os.path.join(d, x) for x in ps])[1].strip()
check('autoname common prefix', an('report_jan.pdf', 'report_feb.pdf', 'report_mar.pdf') == 'name report', an('report_jan.pdf', 'report_feb.pdf'))
check('autoname single file', an('notes.txt') == 'name notes')
check('autoname single folder', an('Отпуск') == 'name Отпуск')
check('autoname parent folder', an('a.jpg', 'notes.txt') == 'name pack', an('a.jpg', 'notes.txt'))
r = run('--autoname', '--lang', '0', 'C:\\x\\IMG_2041.jpg', 'C:\\y\\IMG_2042.jpg')[1].strip()
check('autoname camera series -> category', r == 'name Фото', r)
r = run('--autoname', os.path.join(d, 'a.jpg'), os.path.join(d, 'Отпуск', 'sub', 'x.txt'))[1].strip()
check('autoname shared ancestor folder', r == 'name pack', r)
r = run('--autoname', '--lang', '0', 'C:\\Users\\u\\Desktop\\IMG_20260714_1830.jpg', 'C:\\Users\\u\\Desktop\\IMG_20260716_0900.jpg')[1].strip()
check('autoname photo dates from names', r == 'name Фото 14-16.07.2026', r)
r = run('--autoname', '--lang', '1', 'C:\\Users\\u\\Desktop\\Отчёт март 2026.docx', 'C:\\Users\\u\\Desktop\\Отчёт апрель 2026.xlsx')[1].strip()
check('autoname shared words', r == 'name Отчёт 2026', r)
r = run('--autoname', '--lang', '1', 'C:\\Users\\u\\Desktop\\Снимок экрана 2026-12-14 194930.png', 'C:\\Users\\u\\Desktop\\Снимок экрана 2026-12-13 101010.png')[1].strip()
check('autoname screenshots', r == 'name Screenshots 2026-12-13 - 12-14', r)
out = os.path.join(d, 'out'); os.makedirs(out)
items = [os.path.join(d, x) for x in ['report_jan.pdf', 'Отпуск', 'a.jpg']] + [os.path.join(d, 'Отпуск', 'sub', 'x.txt')]
rc, o = run('--pack', out, 'Мой архив', '1', *items)
p7 = os.path.join(out, 'Мой архив.7z')
check('pack 7z built', rc == 0 and os.path.isfile(p7), o)
rc, o = run('--x', p7, '1')
check('pack 7z roundtrip', rc == 0 and open(os.path.join(out, 'Мой архив', 'Отпуск', 'sub', 'x.txt')).read() == 'x' and os.path.isfile(os.path.join(out, 'Мой архив', 'x.txt')) and os.path.isfile(os.path.join(out, 'Мой архив', 'report_jan.pdf')), o + str(tree(out)))
rc, o = run('--pack', out, 'Мой архив', '1', items[0])
check('pack name conflict (2)', rc == 0 and os.path.isfile(os.path.join(out, 'Мой архив (2).7z')), o)
open(os.path.join(d, 'dup.txt'), 'w').write('1'); os.makedirs(os.path.join(d, 'o2')); open(os.path.join(d, 'o2', 'dup.txt'), 'w').write('2')
rc, o = run('--pack', out, 'dups', '0', os.path.join(d, 'dup.txt'), os.path.join(d, 'o2', 'dup.txt'))
names = sorted(zipfile.ZipFile(os.path.join(out, 'dups.zip')).namelist()) if rc == 0 else []
check('pack duplicate names renamed', names == ['dup (2).txt', 'dup.txt'], o + str(names))
rc, o = run('--pack', d, 'self', '0', d)
names = zipfile.ZipFile(os.path.join(d, 'self.zip')).namelist() if rc == 0 else []
check('pack excludes its own output', rc == 0 and not [x for x in names if 'self.zip' in x], o + str([x for x in names if 'self' in x]))

import random
d = fresh('levels')
src = os.path.join(d, 'data'); os.makedirs(src)
rnd = random.Random(5)
words = ['alpha', 'beta', 'gamma', 'delta', 'архив', 'сжатие', 'pixel', 'orange', 'frame', 'window', 'value', 'size']
for i in range(6):
    open(os.path.join(src, 'log%d.txt' % i), 'w', encoding='utf-8').write(' '.join(rnd.choice(words) + str(rnd.randrange(100)) for _ in range(150000)))
open(os.path.join(src, 'noise.bin'), 'wb').write(bytes(rnd.randrange(256) for _ in range(1 << 20)))
sizes = {}
for fmt in (0, 1):
    for lv in (0, 1, 5, 9):
        o = os.path.join(d, 'o%d%d' % (fmt, lv)); os.makedirs(o)
        rc, out = run('--pack', o, 'L', '%d:%d' % (fmt, lv), src)
        f = os.path.join(o, 'L.' + ('7z' if fmt else 'zip'))
        sizes[(fmt, lv)] = os.path.getsize(f) if rc == 0 else -1
        if lv in (0, 9):
            rc2, out2 = run('--x', f, '0')
            check('level %s %d roundtrip' % ('7z' if fmt else 'zip', lv), rc2 == 0 and rd(os.path.join(o, 'data', 'log3.txt')) == rd(os.path.join(src, 'log3.txt')), out2)
    s = [sizes[(fmt, lv)] for lv in (0, 1, 5, 9)]
    print('    %s sizes 0/1/5/9:' % ('7z' if fmt else 'zip'), s)
    check('%s levels shrink output' % ('7z' if fmt else 'zip'), s[0] > s[1] >= s[2] * 0.99 and s[2] >= s[3] * 0.99 and s[3] > 0 and s[0] > s[3] * 2, str(s))
for fmt, lv in ((0, 0), (0, 6), (0, 9), (1, 1), (1, 5)):
    if (fmt, lv) not in sizes:
        o = os.path.join(d, 'e%d%d' % (fmt, lv)); os.makedirs(o)
        run('--pack', o, 'L', '%d:%d' % (fmt, lv), src)
        sizes[(fmt, lv)] = os.path.getsize(os.path.join(o, 'L.' + ('7z' if fmt else 'zip')))
    rc, out = run('--estimate', str(fmt), str(lv), src)
    est = int(out.split()[1]) if out.startswith('estimate') else -1
    real = sizes[(fmt, lv)]
    err = abs(est - real) / real
    print('    estimate %s L%d: est %d real %d (%.0f%%)' % ('7z' if fmt else 'zip', lv, est, real, err * 100))
    check('estimate %s L%d within 25%%' % ('7z' if fmt else 'zip', lv), err < 0.25, str((est, real)))

print('%d/%d %s' % (n - len(fails), n, 'ALL PASSED' if not fails else 'FAILED: ' + ', '.join(fails)))
sys.exit(1 if fails else 0)
