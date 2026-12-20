#!/usr/bin/env python3
"""获取并生成声宿内置音色库 soundbank/sonahost.sf2。

优先用本机已有的 FluidR3_GM.sf2；没有则从 Debian 仓库下载
fluid-soundfont-gm 包解出。FluidR3 GM 为 MIT 授权（Frank Wen）。
默认完整库随包（约 142MB，128 件乐器+多套鼓组）；--lite 生成约 26MB 精简版。
"""
import os, subprocess, sys, tempfile, urllib.request
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    sys.stderr.reconfigure(encoding='utf-8', errors='replace')
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'soundbank', 'sonahost.sf2')
CANDIDATES = [
    '/usr/share/sounds/sf2/FluidR3_GM.sf2',
    '/usr/share/soundfonts/FluidR3_GM.sf2',
]
DEB_URL = ('http://ftp.debian.org/debian/pool/main/f/fluid-soundfont/'
           'fluid-soundfont-gm_3.1-5.3_all.deb')

def find_or_download():
    for path in CANDIDATES:
        if os.path.exists(path):
            return path
    print('本机没有 FluidR3_GM.sf2，从 Debian 仓库下载（约 130MB）…')
    tmp = tempfile.mkdtemp()
    deb = os.path.join(tmp, 'fluid-soundfont-gm.deb')
    urllib.request.urlretrieve(DEB_URL, deb)
    # 跨平台解包 .deb（ar 归档 + data.tar.*），不依赖 dpkg-deb（Windows/macOS 没有）
    import io, tarfile
    with open(deb, 'rb') as f:
        assert f.read(8) == b'!<arch>\n', '不是 deb 文件'
        while True:
            header = f.read(60)
            if len(header) < 60:
                break
            name = header[0:16].decode().strip()
            size = int(header[48:58].decode().strip())
            data = f.read(size)
            if size % 2:
                f.read(1)
            if name.startswith('data.tar'):
                with tarfile.open(fileobj=io.BytesIO(data)) as tar:
                    tar.extractall(tmp)
                break
    sf2 = os.path.join(tmp, 'usr/share/sounds/sf2/FluidR3_GM.sf2')
    if not os.path.exists(sf2):
        sys.exit('解包后没找到 FluidR3_GM.sf2，请手动安装 fluid-soundfont-gm 后重试')
    return sf2

def main():
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    src = find_or_download()
    if '--lite' in sys.argv:
        trim = os.path.join(ROOT, 'tools', 'trim_soundfont.py')
        subprocess.run([sys.executable, trim, src, OUT], check=True)
    else:
        import shutil
        shutil.copyfile(src, OUT)
    print(f'完成: {OUT} ({os.path.getsize(OUT)/1048576:.1f} MB)')

if __name__ == '__main__':
    main()
