"""Bounds/format gates plus independent decoded sample hashes; no game writes."""
import copy
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('pc_graphics_extract', ROOT/'tools/pc_graphics_extract.py')
ex = importlib.util.module_from_spec(spec)
if spec.loader and (ROOT/'tools/pc_graphics_extract.py').exists():
    spec.loader.exec_module(ex)

class ExtractTests(unittest.TestCase):
    def test_material_dependency_requires_exact_container_slot_and_local_texture(self):
        node='CAB-'+'a'*32;path='assets/test.mat';texture=51;material=-7
        ref={'asset':{'m_FileID':0,'m_PathID':material}}
        containers=[(node,path,ref)]
        tree={'m_Name':'M_test','m_SavedProperties':{'m_TexEnvs':[
            ('_BaseColorMap',{'m_Texture':{'m_FileID':0,'m_PathID':texture}})]}}
        materials=[(node,material,tree)]
        selected={'kind':'material-texture','material_name':'M_test','material_path_id':material,'slot':'_BaseColorMap'}
        result=ex.verify_material_binding(containers,materials,node,texture,path,selected)
        self.assertEqual(result['path_id'],texture)
        self.assertEqual(result['material_path_id'],material)
        for field,value in [('kind','inferred'),('material_name','M_other'),
                            ('material_path_id',True),('material_path_id',-8),('slot','_NormalMap')]:
            bad=dict(selected);bad[field]=value
            with self.subTest(field=field),self.assertRaises(ValueError):
                ex.verify_material_binding(containers,materials,node,texture,path,bad)
        for changed in [('m_FileID',1),('m_FileID',False),('m_PathID',52),('m_PathID',True)]:
            bad=copy.deepcopy(materials);bad[0][2]['m_SavedProperties']['m_TexEnvs'][0][1]['m_Texture'][changed[0]]=changed[1]
            with self.subTest(changed=changed),self.assertRaises(ValueError):
                ex.verify_material_binding(containers,bad,node,texture,path,selected)
        bad=copy.deepcopy(materials);bad[0][2]['m_SavedProperties']['m_TexEnvs']*=2
        for rows,objects in [(containers,bad),(containers,materials*2),
                             ([(node,path,{'asset':{'m_FileID':1,'m_PathID':material}})],materials)]:
            with self.assertRaises(ValueError):
                ex.verify_material_binding(rows,objects,node,texture,path,selected)

    def test_container_must_reference_selected_texture_in_own_cab(self):
        node='CAB-'+'a'*32;path='assets/test.tga';selected=-123456789
        reference={'asset':{'m_FileID':0,'m_PathID':selected}}
        # A Sprite subasset may share the same semantic path with a Texture2D.
        containers=[(node,path,reference),(node,path,{'asset':{'m_FileID':0,'m_PathID':42}})]
        binding=ex.verify_container_binding(containers,node,selected,path)
        self.assertEqual(binding,{'node':node,'file_id':0,'path_id':selected})
        for rows in [[(node,path,{'asset':{'m_FileID':0,'m_PathID':42}})],
                     [('CAB-'+'b'*32,path,reference)],
                     [(node,path,{'asset':{'m_FileID':1,'m_PathID':selected}})],
                     [(node,path,reference),(node,path,reference)],
                     [(node,path,{'asset':{'m_FileID':False,'m_PathID':selected}})]]:
            with self.subTest(rows=rows),self.assertRaises(ValueError):
                ex.verify_container_binding(rows,node,selected,path)
    def test_source_bounds_and_md5_precede_parsing(self):
        with tempfile.TemporaryDirectory(prefix='ufr-pc-assets-test-') as td:
            p=Path(td)/'sample.chk';p.write_bytes(b'abc')
            s={'source_path':str(p),'offset':0,'bytes':3,'file_md5':'900150983cd24fb0d6963f7d28e17f72','outer_chacha_encrypted':False}
            self.assertEqual(ex.read_source(s),b'abc')
            for k,v in [('offset',-1),('offset',True),('bytes',4),('bytes',0),('file_md5','0'*32),('outer_chacha_encrypted',True)]:
                bad=dict(s);bad[k]=v
                with self.subTest(k=k,v=v),self.assertRaises(ValueError):ex.read_source(bad)

    def test_schema_does_not_accept_inferred_or_partial_texture(self):
        valid={'schema':'ufr.pc-graphics-selection.v1','source':{},'texture':{'name':'T_test_D','width':4,'height':4,'format':25,'mip_count':3,'color_space':1,'payload_sha256':'0'*64},'container':'assets/test.tga'}
        ex.validate_selection(valid)
        for k,v in [('schema','other'),('texture',{}),('container','../bad')]:
            bad=copy.deepcopy(valid);bad[k]=v
            with self.subTest(k=k),self.assertRaises(ValueError):ex.validate_selection(bad)
        for k,v in [('width',0),('height',16385),('format',27),('mip_count',2),('mip_count',4),('color_space',7),('payload_sha256','bad')]:
            bad=copy.deepcopy(valid);bad['texture'][k]=v
            with self.subTest(k=k,v=v),self.assertRaises(ValueError):ex.validate_selection(bad)

    def test_rejects_unknown_or_truncated_header(self):
        for data in [b'',b'UnityFS\0'+bytes(128),bytes(256)]:
            with self.assertRaises(ValueError):ex.unpack_bundle(data)

    def test_lz4inv_checks_backreference_and_output_limit(self):
        # Interleaved token literal length3, then literal abc, BE backref3,
        # match length4: abcabca. Hand-encoded independently of decoder.
        self.assertEqual(ex.lz4inv(b'\x03abc\x00\x03',7),b'abcabca')
        for b,n in [(b'\x00\x00\x01',4),(b'\x03ab',3),(b'\x03abc\x00\x00',7),(b'\x03abc\x00\x03',6),(b'\x03abc\x00',7)]:
            with self.subTest(b=b,n=n),self.assertRaises(ValueError):ex.lz4inv(b,n)

    def test_mip_geometry_and_exact_byte_consumption(self):
        levels=ex.mip_layout(4,4,3)
        self.assertEqual([(m['source_bytes'],m['rgba_bytes']) for m in levels],[(16,64),(16,16),(16,4)])
        # One independent all-zero BC7 block is decoded only when its complete mip chain is supplied.
        for payload in [bytes(47),bytes(49)]:
            with self.assertRaises(ValueError):ex.decode_mips(payload,4,4,3)

    def test_rgba32_odd_rectangular_mips_preserve_exact_channels(self):
        # Removing the explicit RGBA branch or using BC block geometry breaks
        # this hand-counted 3x2 -> 1x1 chain (24+4 bytes).
        pixels=bytes([255,0,17,128,0,255,18,129,0,1,255,130,
                      20,21,22,0,30,31,32,254,40,41,42,255,50,51,52,53])
        try:actual,mips=ex.decode_mips(pixels,3,2,2,4)
        except (ValueError,TypeError) as error:self.fail(f'proven RGBA32 source rejected: {error}')
        self.assertEqual(actual,pixels)
        self.assertEqual([(m['source_offset'],m['source_bytes'],m['rgba_offset'],m['rgba_bytes']) for m in mips],
                         [(0,24,0,24),(24,4,24,4)])
        for data in (pixels[:-1],pixels+b'\0'):
            with self.assertRaises(ValueError):ex.decode_mips(data,3,2,2,4)
        for fmt in (True,4.0,27):
            with self.assertRaises(ValueError):ex.decode_mips(pixels,3,2,2,fmt)

    def test_output_path_cannot_enter_game_or_arbitrary_directory(self):
        for p in ['/tmp/output','/Volumes/disk/VFS','/Users/example/Library/Containers/x','/tmp/ufr-pc-assets-x/../VFS']:
            with self.subTest(p=p),self.assertRaises(ValueError):ex.output_directory(Path(p))

    def test_mobile_mapping_cannot_be_asserted_without_hashed_evidence(self):
        with self.assertRaises(ValueError):
            ex.verify_mobile_target({'name':'test'}, 'test', 'assets/test.tga')

    def test_offline_mobile_material_requires_complete_local_semantic_chain(self):
        node='CAB-'+'c'*32;container='assets/foliage/reed.mat'
        binding={'kind':'material-texture','material_name':'M_reed','material_path_id':-7,'slot':'_BaseColorMap'}
        texture={'type':'Texture2D','node':node,'path_id':51,'name':'T_reed_D',
                 'texture':{'m_Width':4,'m_Height':4,'m_TextureFormat':50,'m_MipCount':3,'m_ColorSpace':1}}
        material={'type':'Material','node':node,'path_id':-7,'name':'M_reed',
                  'savedProperties':{'m_TexEnvs':[['_BaseColorMap',{'m_Texture':{'m_FileID':0,'m_PathID':51}}]]}}
        bundle={'type':'AssetBundle','node':node,'container':[[container,{'asset':{'m_FileID':0,'m_PathID':-7}}]]}
        evidence={'schema':'ufr.pc-mobile.graphics-asset-inventory.v1',
                  'versions':[{'node':node,'unityVersion':'2021.3.34f5','targetPlatform':9}],
                  'representatives':[{'side':'mobile','objects':[texture,material,bundle]}]}
        with tempfile.TemporaryDirectory(prefix='ufr-mobile-material-test-',dir='/tmp') as folder:
            path=Path(folder)/'evidence.json'
            target={'name':'T_reed_D','width':4,'height':4,'format':50,'mip_count':3,'color_space':1,
                    'path_id':51,'container':container,'container_binding':binding,
                    'evidence_kind':'offline-paired-material','evidence_path':str(path)}
            def validate(document,selected=None):
                raw=json.dumps(document).encode();path.write_bytes(raw)
                current=dict(target if selected is None else selected,evidence_sha256=hashlib.sha256(raw).hexdigest())
                return ex.verify_mobile_target(current,'T_reed_D',container)
            try:result=validate(evidence)
            except ValueError as error:self.fail(f'proven local mobile material chain rejected: {error}')
            self.assertEqual(result['container_binding']['slot'],'_BaseColorMap')
            self.assertEqual(result['container_binding']['material_path_id'],-7)
            for key,value in [('slot','_NormalMap'),('material_name','M_other'),('material_path_id',51)]:
                bad=copy.deepcopy(target);bad['container_binding'][key]=value
                with self.subTest(key=key),self.assertRaises(ValueError):validate(evidence,bad)
            mutations=[]
            bad=copy.deepcopy(evidence);bad['representatives'][0]['objects'][1]['savedProperties']['m_TexEnvs'][0][1]['m_Texture']['m_FileID']=1;mutations.append(bad)
            bad=copy.deepcopy(evidence);bad['representatives'][0]['objects'].append(copy.deepcopy(texture));mutations.append(bad)
            bad=copy.deepcopy(evidence);bad['representatives'][0]['objects'].append(copy.deepcopy(material));mutations.append(bad)
            bad=copy.deepcopy(evidence);bad['representatives'][0]['objects'][0]['texture']['m_ColorSpace']=0;mutations.append(bad)
            bad=copy.deepcopy(evidence);bad['representatives'][0]['objects'][0]['name']='T_other_D';mutations.append(bad)
            bad=copy.deepcopy(evidence);bad['versions'][0]['targetPlatform']=19;mutations.append(bad)
            bad=copy.deepcopy(evidence);bad['representatives'][0]['objects'][2]['container']*=2;mutations.append(bad)
            for index,bad in enumerate(mutations):
                with self.subTest(index=index),self.assertRaises(ValueError):validate(bad)
            raw=json.dumps(evidence).encode();path.write_bytes(raw+b' ')
            bad=dict(target,evidence_sha256=hashlib.sha256(raw).hexdigest())
            with self.assertRaises(ValueError):ex.verify_mobile_target(bad,'T_reed_D',container)

    def test_offline_external_material_requires_both_cabs_and_exact_file_index(self):
        texture_node='CAB-'+'d'*32;material_node='CAB-'+'e'*32
        container='assets/carpet/textures/carpet_d.tga';material_container='assets/carpet/materials/carpet.mat'
        texture={'type':'Texture2D','node':texture_node,'path_id':51,'name':'T_carpet_D',
                 'texture':{'m_Width':8,'m_Height':8,'m_TextureFormat':50,'m_MipCount':4,'m_ColorSpace':1}}
        material={'type':'Material','node':material_node,'path_id':-7,'name':'M_carpet',
                  'savedProperties':{'m_TexEnvs':[['_BaseColorMap',{'m_Texture':{'m_FileID':2,'m_PathID':51}}]]}}
        objects=[texture,material,
                 {'type':'AssetBundle','node':texture_node,'container':[[container,{'asset':{'m_FileID':0,'m_PathID':51}}]]},
                 {'type':'AssetBundle','node':material_node,'container':[[material_container,{'asset':{'m_FileID':0,'m_PathID':-7}}]]}]
        binding={'kind':'external-material-texture','material_node':material_node,'material_name':'M_carpet',
                 'material_path_id':-7,'material_container':material_container,'slot':'_BaseColorMap','external_file_id':2}
        row={'side':'mobile','objects':objects,
             'versions':[{'node':n,'unityVersion':'2021.3.34f5','targetPlatform':9} for n in (texture_node,material_node)],
             'externals':[{'node':material_node,'files':[{'path':'archive:/CAB-other/CAB-other'},
                            {'path':f'archive:/{texture_node}/{texture_node}'}]}]}
        evidence={'schema':'ufr.pc-mobile.external-material-inventory.v1','representatives':[row]}
        with tempfile.TemporaryDirectory(prefix='ufr-mobile-external-material-test-',dir='/tmp') as folder:
            path=Path(folder)/'evidence.json'
            target={'name':'T_carpet_D','width':8,'height':8,'format':50,'mip_count':4,'color_space':1,
                    'path_id':51,'container':container,'container_binding':binding,
                    'evidence_kind':'offline-paired-external-material','evidence_path':str(path)}
            def validate(document,selected=None):
                raw=json.dumps(document).encode();path.write_bytes(raw)
                current=dict(target if selected is None else selected,evidence_sha256=hashlib.sha256(raw).hexdigest())
                return ex.verify_mobile_target(current,'T_carpet_D',container)
            try:result=validate(evidence)
            except ValueError as error:self.fail(f'proven external mobile material chain rejected: {error}')
            self.assertEqual(result['container_binding']['file_id'],2)
            self.assertEqual(result['container_binding']['texture_node'],texture_node)
            self.assertEqual(result['container_binding']['material_path_id'],-7)
            for key,value in [('kind','material-texture'),('material_node',texture_node),('material_name','other'),
                              ('material_container','assets/other.mat'),('material_path_id',True),
                              ('slot','_NormalMap'),('external_file_id',True),('external_file_id',0),('external_file_id',1),('external_file_id',3)]:
                bad=copy.deepcopy(target);bad['container_binding'][key]=value
                with self.subTest(key=key,value=value),self.assertRaises(ValueError):validate(evidence,bad)
            mutations=[]
            def mutate(change):
                bad=copy.deepcopy(evidence);change(bad['representatives'][0]);mutations.append(bad)
            for key,value in [('m_FileID',False),('m_FileID',0),('m_FileID',1),('m_FileID',3),('m_PathID',True),('m_PathID',52)]:
                mutate(lambda r,k=key,v=value:r['objects'][1]['savedProperties']['m_TexEnvs'][0][1]['m_Texture'].__setitem__(k,v))
            for value in [f'archive:/{texture_node}/CAB-other',f'archive:/other/{texture_node}',f'archive:/{texture_node}/{texture_node}/../other']:
                mutate(lambda r,v=value:r['externals'][0]['files'][1].__setitem__('path',v))
            mutate(lambda r:r['externals'].append(copy.deepcopy(r['externals'][0])))
            mutate(lambda r:r['objects'].append(copy.deepcopy(r['objects'][0])))
            mutate(lambda r:r['objects'].append(copy.deepcopy(r['objects'][1])))
            mutate(lambda r:r['objects'][1]['savedProperties']['m_TexEnvs'].extend(copy.deepcopy(r['objects'][1]['savedProperties']['m_TexEnvs'])))
            for index in (2,3):mutate(lambda r,i=index:r['objects'][i]['container'].extend(copy.deepcopy(r['objects'][i]['container'])))
            mutate(lambda r:r['objects'][0]['texture'].__setitem__('m_ColorSpace',0))
            mutate(lambda r:r['objects'][0].__setitem__('path_id',51.0))
            mutate(lambda r:r['objects'][1].__setitem__('path_id',-7.0))
            for field,value in [('m_ColorSpace',True),('m_Width',8.0),('m_Height',8.0),
                                ('m_TextureFormat',50.0),('m_MipCount',4.0)]:
                mutate(lambda r,k=field,v=value:r['objects'][0]['texture'].__setitem__(k,v))
            mutate(lambda r:r['versions'][0].__setitem__('targetPlatform',19))
            mutate(lambda r:r['versions'][1].__setitem__('unityVersion','2022.3'))
            mutate(lambda r:r['versions'].append(copy.deepcopy(r['versions'][0])))
            for index,bad in enumerate(mutations):
                with self.subTest(mutation=index),self.assertRaises(ValueError):validate(bad)
            # Equal numeric IDs in different CABs are valid; booleans must not
            # masquerade as those integer object IDs (True == 1 in Python).
            one=copy.deepcopy(evidence);r=one['representatives'][0]
            r['objects'][0]['path_id']=r['objects'][1]['path_id']=1
            r['objects'][1]['savedProperties']['m_TexEnvs'][0][1]['m_Texture']['m_PathID']=1
            for i in (2,3):r['objects'][i]['container'][0][1]['asset']['m_PathID']=1
            selected=copy.deepcopy(target);selected['path_id']=selected['container_binding']['material_path_id']=1
            self.assertEqual(validate(one,selected)['container_binding']['material_path_id'],1)
            for index in (0,1):
                bad=copy.deepcopy(one);bad['representatives'][0]['objects'][index]['path_id']=True
                with self.subTest(boolean_object=index),self.assertRaises(ValueError):validate(bad,selected)
            raw=json.dumps(evidence).encode();path.write_bytes(raw+b' ')
            with self.assertRaises(ValueError):ex.verify_mobile_target(dict(target,evidence_sha256=hashlib.sha256(raw).hexdigest()),'T_carpet_D',container)

    def test_result_writes_exact_bytes_and_refuses_overwrite(self):
        with tempfile.TemporaryDirectory(prefix='ufr-pc-assets-test-') as td:
            data=b'rgba'
            meta={'schema':'ufr.texture-upload-sample.v1','name':'sample','payload_bytes':4,
                  'sha256':hashlib.sha256(data).hexdigest()}
            result=ex.write_result(meta,data,Path(td))
            written=json.loads(result.read_text())
            self.assertEqual(Path(written['payload_path']).read_bytes(),b'rgba')
            with self.assertRaises(ValueError):ex.write_result(meta,data,Path(td))
            bad=dict(meta,name='../escaped')
            with self.assertRaises(ValueError):ex.write_result(bad,data,Path(td))
            bad=dict(meta,name='corrupt',sha256='0'*64)
            with self.assertRaises(ValueError):ex.write_result(bad,data,Path(td))
            self.assertFalse((Path(td)/'corrupt.rgba-mips').exists())

    @unittest.skipUnless(os.environ.get('UFR_PC_ASSET_INTEGRATION')=='1','explicit local read-only integration opt-in')
    def test_pc_external_carpet_material_is_read_from_exact_verified_source(self):
        selection=json.loads((ROOT/'validation/20261018-pc-graphics/extractor-carpet-external-selection-20261026.json').read_text())
        meta,pixels=ex.extract(selection)
        self.assertEqual(meta['container_binding'].get('kind'),'external-material-texture')
        self.assertEqual(meta['container_binding']['file_id'],2)
        self.assertEqual(meta['container_binding']['slot'],'_BaseColorMap')
        self.assertEqual(len(pixels),89478484)
        binding=selection['external_material_binding']
        inv=json.loads((ROOT/'validation/20261018-pc-graphics/scenery-carpet-paired-inventory-20261026.json').read_text())
        row=next(r for r in inv['representatives'] if r['side']=='pc')
        texture=next(o for o in row['objects'] if o['type']=='Texture2D')
        refs=[(o['node'],p,ref) for o in row['objects'] if o['type']=='AssetBundle' for p,ref in o['container']]
        for bad in [dict(binding,source=dict(binding['source'],file_md5='0'*32)),
                    dict(binding,source=dict(binding['source'],bytes=binding['source']['bytes']-1)),
                    dict(binding,material_node='CAB-'+'0'*32),dict(binding,external_file_id=1)]:
            with self.subTest(binding=bad),self.assertRaises(ValueError):
                ex.verify_external_material_source(refs,texture['node'],texture['path_id'],selection['container'],bad)
        both=copy.deepcopy(selection);both['container_binding']={'kind':'material-texture'}
        with self.assertRaises(ValueError):ex.validate_selection(both)

    @unittest.skipUnless(os.environ.get('UFR_PC_ASSET_INTEGRATION')=='1','explicit local read-only integration opt-in')
    def test_valid_sample_header_mutations_are_rejected(self):
        selection=json.loads((ROOT/'validation/20261018-pc-graphics/extractor-ui-selection.json').read_text())
        original=ex.read_source(selection['source'])
        for index in [14,22]:  # encFlags and archiveFlags in the observed big-endian header
            data=bytearray(original);data[index]^=1
            with self.subTest(index=index),self.assertRaises(ValueError):ex.unpack_bundle(bytes(data))
        with self.assertRaises(ValueError):ex.unpack_bundle(original[:-1])

    @unittest.skipUnless(os.environ.get('UFR_PC_ASSET_INTEGRATION')=='1','explicit local read-only integration opt-in')
    def test_known_ui_and_character_all_mips_match_independent_hashes(self):
        for name,sha,n in [('ui','d1eab3dc17720e2e3ece77c7d9e53336d857796ac3954b4b9cefeb86006cd552',50176),('character','84d094c704ce6671170f74f656546269553124be5a961527e1d0fe3a0a714628',5592404),('live-effect','908a99ad0df00dbdaa36fc8e0d9c88d1c501252818b13056bc6f8d4b30488592',174764),('scenery','53284cb96ba876c705e93586e80c4241d1a0eb5090de5ffad1c5b43cc336439b',1398100)]:
            sel=json.loads((ROOT/f'validation/20261018-pc-graphics/extractor-{name}-selection.json').read_text())
            meta,data=ex.extract(sel)
            self.assertEqual(len(data),n);self.assertEqual(hashlib.sha256(data).hexdigest(),sha)
            self.assertEqual(meta['schema'],'ufr.texture-upload-sample.v1')
            self.assertEqual(meta['linear'],name=='ui')
            self.assertEqual(meta['mips'][-1]['width'],112 if name=='ui' else 1)
            if 'mobile_target' in sel:
                bad=copy.deepcopy(sel['mobile_target']);bad['width']+=1
                with self.assertRaises(ValueError):ex.verify_mobile_target(bad,meta['name'],meta['container'])
                bad=copy.deepcopy(sel['mobile_target']);bad['evidence_sha256']='0'*64
                with self.assertRaises(ValueError):ex.verify_mobile_target(bad,meta['name'],meta['container'])
            self.assertIn('path_id',meta);self.assertIn('container',meta)
            self.assertEqual(meta['container_binding']['path_id'],meta['path_id'])
            if name=='scenery':
                self.assertEqual(meta['container_binding']['slot'],'_BaseColorMap')
                self.assertEqual(meta['container_binding']['material_path_id'],-8477751558960535955)
                bad=copy.deepcopy(sel);bad.pop('container_binding')
                with self.assertRaises(ValueError):ex.extract(bad)
            if name=='live-effect':
                self.assertEqual(meta['mobile_target']['width'],192)
                self.assertEqual(meta['mobile_target']['evidence_index'],2628)

    @unittest.skipUnless(os.environ.get('UFR_PC_ASSET_INTEGRATION')=='1','explicit local read-only integration opt-in')
    def test_pc_ui_rgba32_pair_matches_verified_pixels_and_mobile_dimensions(self):
        # Two independently header-hashed UI backgrounds exercise real RGBA32
        # passthrough (no BC7 block geometry) and the paired mobile sprite sizes.
        cases=[('right','ae687a2675a98f1494d0481906b74df94861aef998ced42dfe4d7513ed28043d',21189120,2759,1920,2048,1425),
               ('left','c58573f3f771892c31236f8a1c73a6b79aab2f3d1c4b54378bc825c3f016dc04',21181440,2758,1920,2048,1426)]
        for side,sha,size,width,height,mobile_width,mobile_height in cases:
            selection=json.loads((ROOT/f'validation/20261018-pc-graphics/extractor-ui-rgba32-{side}-selection-20261027.json').read_text())
            meta,pixels=ex.extract(selection)
            self.assertEqual(len(pixels),size)
            self.assertEqual(hashlib.sha256(pixels).hexdigest(),sha)
            self.assertEqual((meta['source_format'],meta['width'],meta['height'],meta['mip_count']),(4,width,height,1))
            self.assertTrue(meta['linear'])
            self.assertEqual(meta['source_payload_sha256'],sha)
            self.assertEqual(meta['container_binding']['path_id'],meta['path_id'])
            self.assertEqual(meta['container_binding']['file_id'],0)
            self.assertEqual(meta['container'],selection['container'])
            self.assertEqual((meta['mobile_target']['width'],meta['mobile_target']['height']),(mobile_width,mobile_height))
            self.assertEqual((meta['mobile_target']['format'],meta['mobile_target']['mip_count']),(48,1))

if __name__=='__main__':unittest.main()
