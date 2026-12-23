"""Tests of the IR pack importer's rules. Run: python3 -m unittest tools/test_import_ir_packs.py"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(__file__))
import import_ir_packs as P  # noqa: E402


class Rules(unittest.TestCase):
    def test_category_from_cabinet_size(self):
        self.assertEqual(P.category_of('Pack/Vox_V412_BN_Closed_4x12/x.wav'), 'cabinets/guitar/4x12')
        self.assertEqual(P.category_of('Pack/Orange_PPC112_Vintage_30_Closed1x12/x.wav'), 'cabinets/guitar/1x12')
        self.assertEqual(P.category_of('Pack/Tony_Iommi_1990_TI412S/x.wav'), 'cabinets/guitar/4x12')
        self.assertEqual(P.category_of('Pack/Laney_LA212_G12M/x.wav'), 'cabinets/guitar/2x12')
        self.assertEqual(P.category_of('Bass pack/SVT 8x10/x.wav'), 'cabinets/bass/8x10')
        self.assertEqual(P.category_of('Bass pack/B410/x.wav'), 'cabinets/bass/4x10')
        self.assertEqual(P.category_of('Bass pack/Bass 1x15/x.wav'), 'cabinets/bass/1x15')
        self.assertEqual(P.category_of('Halls/Big hall.wav'), '')

    def test_variant_rate_and_length(self):
        self.assertEqual(P.variant_of('Pack/Cab/48.0 kHz/500 ms/Shure SM57/a.wav'), (48000, 500, 'Pack/Cab/Shure SM57/a.wav'))
        self.assertEqual(P.variant_of('Pack/Cab/44.1 kHz/200ms/a.wav'), (44100, 200, 'Pack/Cab/a.wav'))
        self.assertEqual(P.variant_of('Plain/a.wav'), (None, None, 'Plain/a.wav'))

    def test_pick_prefers_the_engine_rate_then_the_length(self):
        files = ['P/C/44.1 kHz/500 ms/a.wav', 'P/C/48.0 kHz/200 ms/a.wav', 'P/C/48.0 kHz/500 ms/a.wav', 'P/C/96.0 kHz/500 ms/a.wav']
        self.assertEqual(P.pick(files, 48000, 500), ['P/C/48.0 kHz/500 ms/a.wav'])
        self.assertEqual(P.pick(files[:1] + files[3:], 48000, 500), ['P/C/44.1 kHz/500 ms/a.wav'], 'closest rate')
        self.assertEqual(P.pick(['P/C/48.0 kHz/200 ms/a.wav', 'P/C/48.0 kHz/500 ms/a.wav'], 48000, 200), ['P/C/48.0 kHz/200 ms/a.wav'])

    def test_collection_and_name(self):
        self.assertEqual(P.collection_of('Vendor.Blue.Speaker.1962.IR.Collection.Impulse.Responses.WAV/x/a.wav'), 'Vendor Blue Speaker 1962')
        self.assertEqual(P.collection_of('Vendor.Amber.Amps.Impulse.Response.Collection.Impulse.Responses.WAV/a.wav'), 'Vendor Amber Amps')
        self.assertEqual(P.name_of('x/Blue V412 BN Green 412 C SM57 Thin Vendor.wav', 'Vendor'), 'Blue V412 BN Green 412 C SM57 Thin.wav')
        self.assertEqual(P.name_of('x/Blue V412 Thin Vendor.wav'), 'Blue V412 Thin Vendor.wav', 'no suffix given: the name stays')
        self.assertEqual(P.name_of('x/Room.wav'), 'Room.wav')


if __name__ == '__main__':
    unittest.main()
