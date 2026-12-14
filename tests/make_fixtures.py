import os, sys, io, zipfile, tarfile, gzip, bz2, lzma, subprocess, binascii, shutil, random

root = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(os.path.dirname(root), 'third_party', 'src', 'libarchive-3.8.1', 'libarchive', 'test')
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
def p(n): return os.path.join(out, n)

def uudecode(name, dst):
    data = bytearray()
    for line in open(os.path.join(src, name), 'rb'):
        if line.startswith(b'begin') or line.startswith(b'end') or not line.strip(): continue
        try: data += binascii.a2b_uu(line)
        except binascii.Error:
            n = (line[0] - 32) & 63
            data += binascii.a2b_uu(line[:int((n * 4 + 2) // 3) + 1])
    open(p(dst), 'wb').write(bytes(data))

def mkzip(name, files, comp=zipfile.ZIP_DEFLATED):
    with zipfile.ZipFile(p(name), 'w', comp) as z:
        for n, d in files: z.writestr(n, d)

mkzip('single_root.zip', [('Project/a.txt', 'alpha'), ('Project/sub/b.txt', 'beta')])
mkzip('multi.zip', [('a.txt', 'one'), ('b.txt', 'two'), ('dir/c.txt', 'three')])
mkzip('single_file.zip', [('readme.txt', 'hello')])
mkzip('utf8.zip', [('Документы/отчёт.txt', 'отчёт'), ('Документы/中文.txt', 'zh')])
mkzip('evil.zip', [('../evil.txt', 'x'), ('/abs.txt', 'x'), ('sub/../../evil2.txt', 'x'), ('con.txt', 'x'), ('bad:na?me.txt', 'x'), ('trail. ', 'x'), ('ok.txt', 'fine')])

buf = io.BytesIO()
with zipfile.ZipFile(buf, 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('PAPKA0/XXXXXX.txt', 'cp866 text')
    z.writestr('PAPKA0/second.txt', 'second')
raw = buf.getvalue()
raw = raw.replace(b'PAPKA0', 'Папка'.encode('cp866') + b'1').replace(b'XXXXXX', 'Привет'.encode('cp866'))
open(p('cp866.zip'), 'wb').write(raw)

with tarfile.open(p('linky.tar.gz'), 'w:gz') as t:
    for n, d in [('linky/file.txt', b'data')]:
        ti = tarfile.TarInfo(n); ti.size = len(d); t.addfile(ti, io.BytesIO(d))
    ti = tarfile.TarInfo('linky/escape'); ti.type = tarfile.SYMTYPE; ti.linkname = '../../../../Windows'; t.addfile(ti)
for mode, ext in [('w:xz', 'tar.xz'), ('w:bz2', 'tar.bz2'), ('w', 'tar')]:
    with tarfile.open(p('pkg.' + ext), mode) as t:
        for n, d in [('pkg/x.txt', b'x' * 1000), ('pkg/y/z.txt', b'zzz')]:
            ti = tarfile.TarInfo(n); ti.size = len(d); t.addfile(ti, io.BytesIO(d))
shutil.copy(p('pkg.tar'), p('pkgz.tar'))
subprocess.run(['zstd', '-q', '-f', p('pkgz.tar'), '-o', p('pkgz.tar.zst')], check=True)
os.remove(p('pkgz.tar'))
open(p('notes.txt.gz'), 'wb').write(gzip.compress(b'gz single file\n' * 100))
open(p('data.bin.xz'), 'wb').write(lzma.compress(b'\x01\x02' * 5000))
open(p('bad.zip'), 'wb').write(bytes(random.Random(1).randrange(256) for _ in range(5000)))
open(p('empty.zip'), 'wb').write(b'PK\x05\x06' + b'\0' * 18)

rnd = random.Random(7)
big = bytes(rnd.randrange(256) for _ in range(1 << 20)) * 4 + b'A' * (40 << 20)
with zipfile.ZipFile(p('big.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('big/payload.bin', big)
    for i in range(300): z.writestr('big/many/f%03d.txt' % i, 'n%d' % i)

uudecode('test_read_format_7zip_lzma2.7z.uu', 'lzma2.7z')
uudecode('test_read_format_7zip_bcj2_bzip2.7z.uu', 'bcj2.7z')
uudecode('test_read_format_7zip_encryption.7z.uu', 'enc.7z')
uudecode('test_read_format_rar.rar.uu', 'old.rar')
uudecode('test_read_format_rar5_stored.rar.uu', 'r5.rar')
uudecode('test_read_format_rar5_encrypted.rar.uu', 'enc5.rar')
for i in range(1, 7): uudecode('test_rar_multivolume_multiple_files.part%d.rar.uu' % i, 'mv.part%d.rar' % i)
uudecode('test_read_format_zip_winzip_aes256.zip.uu', 'aes.zip')
uudecode('test_read_format_zip_traditional_encryption_data.zip.uu', 'zipcrypto.zip')
d = open(p('lzma2.7z'), 'rb').read()
open(p('split.7z.001'), 'wb').write(d[:len(d) // 2]); open(p('split.7z.002'), 'wb').write(d[len(d) // 2:])
print(len(os.listdir(out)), 'fixtures')
