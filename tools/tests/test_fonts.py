"""Font routing covers variable Chinese card data without a fixed-name subset."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('font_builder',ROOT/'tools/generate_fonts.py')
fonts=importlib.util.module_from_spec(spec);spec.loader.exec_module(fonts)


class FontPlanTests(unittest.TestCase):
    def test_business_and_answers_are_native20_with_broad_dynamic_fallback(self):
        self.assertTrue(hasattr(fonts,'build_plan'),'missing font coverage planner')
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);(root/'main').mkdir();(root/'assets/content').mkdir(parents=True)
            (root/'main/passport_ui.c').write_text('const char *title="名片相册";')
            (root/'main/passport_card.c').write_text('const char *empty="未设置";')
            (root/'assets/content/answers.json').write_text(json.dumps(['尝试新方向'],ensure_ascii=False))
            (root/'assets/fonts').mkdir()
            (root/'assets/fonts/mini-program-accepted.txt').write_text('喆玥𤩽')
            plan=fonts.build_plan(root)
            self.assertTrue(set(map(ord,'喆玥𤩽')) <= (plan['p_font_20']['codepoints']|plan['p_font_card_20']['codepoints']))
            body=plan['p_font_20'];fallback=plan['p_font_card_20'];title=plan['p_font_24']
            for c in '名片相册未设置尝试新方向':
                self.assertIn(ord(c),body['codepoints'])
            for c in '名片相册未设置':self.assertIn(ord(c),title['codepoints'])
            self.assertNotIn(ord('尝'),title['codepoints'])
            for c in '赵钱孙李周吴郑王欧阳龚':
                self.assertIn(ord(c),body['codepoints']|fallback['codepoints'])
            self.assertEqual(body['native_px'],20);self.assertEqual(body['bpp'],4)
            self.assertEqual(title['native_px'],24);self.assertEqual(title['bpp'],4)
            self.assertTrue('p_font_answers_32' in plan,'Missing native answer32 subset')
            book=plan['p_font_answers_32']
            self.assertEqual(book['native_px'],32);self.assertEqual(book['bpp'],4)
            self.assertEqual(book['codepoints'],{ord(c) for c in '尝试新方向'})
            self.assertEqual(fallback['native_px'],20);self.assertEqual(fallback['bpp'],2)
            self.assertEqual(body['fallback'],'p_font_card_20')
            self.assertGreater(len(fallback['codepoints']),6000)
            self.assertFalse(body['codepoints']&fallback['codepoints'])
            self.assertNotIn('p_font_14',plan)
            self.assertEqual(plan['p_font_16']['native_px'],16)
            self.assertLess(len(plan['p_font_16']['codepoints']),500)

    def test_missing_actual_glyphs_fail_instead_of_silent_substitution(self):
        self.assertTrue(hasattr(fonts,'validate_coverage'),'missing coverage validation')
        plan={'actual':{'codepoints':{ord('名'),ord('片')}}}
        with self.assertRaisesRegex(ValueError,'片'):fonts.validate_coverage(plan,{ord('名')})
        fonts.validate_coverage(plan,{ord('名'),ord('片')})

if __name__=='__main__':unittest.main()
