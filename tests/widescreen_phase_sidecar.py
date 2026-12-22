"""Authoring format compatibility and native entry selectors for side animation."""
from pathlib import Path
import importlib.util,sys,tempfile,unittest,struct
if any(importlib.util.find_spec(m) is None for m in ('cv2','numpy','PIL')):
 sys.stderr.write('OpenCV, NumPy and Pillow required for authoring\n');sys.exit(77)
spec=importlib.util.spec_from_file_location('wide',Path(__file__).resolve().parents[1]/'docs/assets/hd-widescreen/prepare.py');wide=importlib.util.module_from_spec(spec);spec.loader.exec_module(wide)
class SidecarTest(unittest.TestCase):
 def row(self,kind=0):return dict(group=0,key='1234567890abcdef',bounds=[-56,376,0,224],positions=[(-56,0)],kind=kind,depths=[4094] if kind else [])
 def decode(self,data):
  with tempfile.TemporaryDirectory() as d:
   p=Path(d)/'wide.bin';p.write_bytes(data);return wide.read_sidecar(p)
 def test_legacy_bytes_unchanged(self):
  for kind in [0,1]:
   r=self.row(kind);expected=(b'PEW2' if kind else b'PEW1')+struct.pack('<I',1)+struct.pack('<IIQiiii',0,1,int(r['key'],16),*r['bounds'])+(struct.pack('<I',1) if kind else b'')+struct.pack('<hh',-56,0)+(struct.pack('<H',4094) if kind else b'');self.assertEqual(wide.encode_sidecar([r]),expected);self.assertEqual(wide.encode_sidecar(self.decode(expected)),expected)
 def test_mixed_static_and_selected_phases(self):
  a=self.row();b=self.row(2);b['entry']=7;c=self.row(2);c['entry']=8;blob=wide.encode_sidecar([a,b,c]);self.assertEqual(blob[:4],b'PEW3');rows=self.decode(blob);self.assertEqual([r.get('entry') for r in rows],[None,7,8]);self.assertEqual(wide.encode_sidecar(rows),blob)
 def test_invalid_selector_and_trailing_bytes(self):
  r=self.row(2);r['entry']=-1
  with self.assertRaises(ValueError):wide.encode_sidecar([r])
  r['entry']=7
  with self.assertRaises(ValueError):self.decode(wide.encode_sidecar([r])+b'bad')
if __name__=='__main__':unittest.main()
