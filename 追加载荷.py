#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
把 HTML 追加到启动器 exe 尾部，生成最终单文件。

格式：  [启动器 PE][HTML 原始字节][8字节魔数 'DMHTMv01'][4字节小端长度]
启动器 load_payload() 从末尾倒着读 12 字节，验魔数、取长度，再读出 HTML。

用法： python3 追加载荷.py 启动器.exe 点名表优化版.html 输出.exe
"""
import struct
import sys
import hashlib

MAGIC = b'DMHTMv01'


def main(exe_path, html_path, out_path):
    exe = open(exe_path, 'rb').read()
    html = open(html_path, 'rb').read()
    if len(html) < 1024:
        sys.exit('HTML 太小，可能不是完整页面')
    if exe[:2] != b'MZ':
        sys.exit('启动器不是合法的 PE 文件')
    # 长度用 4 字节小端无符号，与 C 里的 tail[8..11] 拼法一致
    trailer = MAGIC + struct.pack('<I', len(html))
    data = exe + html + trailer
    with open(out_path, 'wb') as f:
        f.write(data)
    print('启动器      %d 字节' % len(exe))
    print('HTML        %d 字节  sha256=%s' % (len(html), hashlib.sha256(html).hexdigest()))
    print('尾部索引    %d 字节  magic=%s len=%d' % (len(trailer), MAGIC.decode(), len(html)))
    print('输出        %s  (%d 字节)' % (out_path, len(data)))


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit('用法: python3 追加载荷.py <启动器.exe> <页面.html> <输出.exe>')
    main(sys.argv[1], sys.argv[2], sys.argv[3])
