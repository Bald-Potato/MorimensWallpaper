"""Run with Python 3.9+ after editing the self-contained HTML files."""
from pathlib import Path
from hashlib import sha256
import re

root = Path(__file__).resolve().parents[1]
items = [
    ('ramona', '拉蒙娜动态壁纸', 'png'),
    ('tawi', '塔薇动态壁纸', 'jpg'),
]
rows = []
for key, title, ext in items:
    assert re.fullmatch('[a-z][a-z0-9_-]{0,31}', key)
    assert re.fullmatch(r'[\u4e00-\u9fffA-Za-z0-9_-]{1,48}', title)
    assert ext in ('png','jpg') and (root/'covers'/f'{key}.{ext}').is_file()
    data = (root/'wallpapers'/f'{title}.html').read_bytes()
    assert 0 < len(data) <= 64*1024*1024
    rows.append('\t'.join([key, title, ext, str(len(data)), sha256(data).hexdigest()]))
assert len(set(i[0] for i in items)) == len(items) <= 100
(root/'catalog.tsv').write_bytes(('\n'.join(rows)+'\n').encode())

