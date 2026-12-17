# puts djcheck.wasm (base64) into docs/XORBIT paste.html between its /*WASM*/ markers
import base64, re, sys, os
here = os.path.dirname(os.path.abspath(__file__))
page = os.path.join(here, '..', '..', 'docs', 'XORBIT paste.html')
b64 = base64.b64encode(open(os.path.join(here, 'djcheck.wasm'), 'rb').read()).decode()
s = open(page, encoding='utf-8', newline='').read()
s2, n = re.subn(r'/\*WASM\*/"[^"]*"/\*WASM\*/', '/*WASM*/"' + b64 + '"/*WASM*/', s)
assert n == 1, n
open(page, 'w', encoding='utf-8', newline='').write(s2)
print('embedded', len(b64), 'chars')
