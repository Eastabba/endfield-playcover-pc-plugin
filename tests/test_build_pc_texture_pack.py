import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest

spec=importlib.util.spec_from_file_location('pc_pack',Path(__file__).resolve().parents[1]/'tools/build_pc_texture_pack.py')
pack=importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)

class PackBuilderTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory(prefix='ufr-pc-pack-tests-');self.addCleanup(self.tmp.cleanup)
        self.p=Path(self.tmp.name)/'mips.rgba';self.p.write_bytes(bytes(range(20)))
        self.sample={'schema':'ufr.texture-upload-sample.v1','name':'fixture','destination_format':4,
          'linear':False,'payload_path':str(self.p),'payload_bytes':20,'sha256':hashlib.sha256(bytes(range(20))).hexdigest(),
          'source':{'name':'Data/Bundles/Windows/main/fixture.ab','file_md5':'0123456789abcdef0123456789abcdef'},
          'container':'assets/fixture.png','mips':[{'level':0,'width':2,'height':2,'rgba_offset':0,'rgba_bytes':16},
          {'level':1,'width':1,'height':1,'rgba_offset':16,'rgba_bytes':4}]}
    def test_explicit_mip_payload_is_preserved(self):
        raw=pack.compile_samples([self.sample])
        self.assertEqual(raw[:12],b'UFRPTX1\0\x01\0\0\0')
        manifest_bytes,payload_bytes,reserved=struct.unpack_from('<IQQ',raw,12)
        self.assertEqual(payload_bytes,20);self.assertEqual(reserved,0)
        self.assertEqual(raw[32+manifest_bytes:],bytes(range(20)))
        e=json.loads(raw[32:32+manifest_bytes])['entries'][0]
        self.assertEqual((e['width'],e['height'],e['mip_count'],e['format']),(2,2,2,4))
        self.assertEqual(e['target'],{'mode':'probe'})
    def test_corrupt_decoded_source_is_rejected(self):
        self.p.write_bytes(bytes(20))
        with self.assertRaises(ValueError):pack.compile_samples([self.sample])
    def test_noncontiguous_mip_layout_is_rejected(self):
        self.sample['mips'][1]['rgba_offset']=15
        with self.assertRaises(ValueError):pack.compile_samples([self.sample])
    def test_duplicate_identity_is_rejected(self):
        with self.assertRaises(ValueError):pack.compile_samples([self.sample,self.sample])
    def test_bc7_payload_is_preserved_as_platform_compression(self):
        payload=bytes(range(16));self.p.write_bytes(payload)
        self.sample.update(destination_format=25,payload_bytes=16,sha256=hashlib.sha256(payload).hexdigest(),
            mips=[{'level':0,'width':4,'height':4,'rgba_offset':0,'rgba_bytes':16}])
        raw=pack.compile_samples([self.sample]);size=struct.unpack_from('<I',raw,12)[0]
        e=json.loads(raw[32:32+size])['entries'][0]
        self.assertEqual((e['format'],e['width'],e['height'],e['bytes']),(25,4,4,16))
        self.assertEqual(raw[32+size:],payload)

    def test_bc5_requires_linear_color_space(self):
        payload=bytes(range(16));self.p.write_bytes(payload)
        self.sample.update(destination_format=27,linear=True,payload_bytes=16,sha256=hashlib.sha256(payload).hexdigest(),
            mips=[{'level':0,'width':4,'height':4,'rgba_offset':0,'rgba_bytes':16}])
        raw=pack.compile_samples([self.sample]);size=struct.unpack_from('<I',raw,12)[0]
        e=json.loads(raw[32:32+size])['entries'][0]
        self.assertEqual(e['format'],27);self.assertTrue(e['linear'])
        self.sample['linear']=False
        with self.assertRaises(ValueError):pack.compile_samples([self.sample])
    def test_probe_does_not_imply_verified_material_mapping(self):
        self.sample['target']={'mode':'material','verified':False}
        with self.assertRaises(ValueError):pack.compile_samples([self.sample])
    def test_additional_materials_preserve_exact_shader_and_reject_ambiguity(self):
        target={'mode':'material','verified':True,'material':'M_body','shader':'HGRP/Skin','slot':'_BaseMap',
                'evidence':'fixture','width':2,'height':2,'format':4,'mip_count':2,
                'additional_materials':[{'material':'M_brow','shader':'HGRP/Eye'}]}
        self.sample['target']=target
        raw=pack.compile_samples([self.sample]);size=struct.unpack_from('<I',raw,12)[0]
        self.assertEqual(json.loads(raw[32:32+size])['entries'][0]['target'],target)
        for value in ['invalid',['invalid'],[{'material':'M_brow','shader':''}],
                      [{'material':'M_body','shader':'HGRP/Eye'}],
                      [{'material':'M_brow','shader':'HGRP/Eye'},{'material':'M_brow','shader':'HGRP/Skin'}]]:
            self.sample['target']=dict(target,additional_materials=value)
            with self.subTest(value=value),self.assertRaises(ValueError):pack.compile_samples([self.sample])

if __name__=='__main__':unittest.main(verbosity=2)
