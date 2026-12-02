"""Lossless storage must preserve every original RGB565 module, including row ends."""
from pathlib import Path
import importlib.util
import struct
import unittest

ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('art',ROOT/'tools/build_art.py')
art=importlib.util.module_from_spec(spec);spec.loader.exec_module(art)

class PaletteTests(unittest.TestCase):
    def check_pixels(self,raw,w,h):
        packed,stride=art.pack_two_color_rgb565(raw,w,h)
        self.assertEqual(len(packed),8+stride*h)
        decoded=[]
        for y in range(h):
            for x in range(w):
                i=(packed[8+y*stride+x//8]>>(7-x%8))&1
                b,g,r,a=packed[4*i:4*i+4]
                self.assertEqual(a,255)
                decoded.append((r>>3)<<11|(g>>2)<<5|(b>>3))
        self.assertEqual(struct.pack('<'+'H'*len(decoded),*decoded),raw)
        return packed

    def test_actual_qr_and_unaligned_rows(self):
        raw=(ROOT/'assets/art/guide_qr.rgb565').read_bytes()
        self.assertEqual(len(raw),180*180*2)
        self.assertLess(len(self.check_pixels(raw,180,180)),4200)
        raw=struct.pack('<27H',*([0xabc5,0x1023,0xabc5]*9))
        self.check_pixels(raw,9,3)

    def test_incompatible_input_is_rejected(self):
        for raw,w,h in [(b'',1,1),(b'\0\0',0,1),(struct.pack('<3H',0,1,2),3,1)]:
            with self.assertRaises(ValueError):art.pack_two_color_rgb565(raw,w,h)

if __name__=='__main__':unittest.main()
