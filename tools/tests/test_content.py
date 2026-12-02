"""The production catalog is answers only; no obsolete vocabulary payload."""
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[2]
SPEC=importlib.util.spec_from_file_location('content_builder',ROOT/'tools/build_content.py')
build=importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(build)


class ContentTests(unittest.TestCase):
    def test_shipped_corpus_is_expanded_unique_and_readable_at_native_size(self):
        answers=json.loads((ROOT/'assets/content/answers.json').read_text())
        self.assertEqual(len(answers),384)
        self.assertEqual(len(set(answers)),384)
        build.validate_answers(answers)
        self.assertLessEqual(max(map(len,answers)),8)

    def test_empty_duplicate_overlong_nonchinese_and_control_answers_are_rejected(self):
        answers=json.loads((ROOT/'assets/content/answers.json').read_text())
        for bad in [answers[:299],answers*3,[answers[0]]*384,
                    ['长'*9]+answers[1:],['']+answers[1:],['abc']+answers[1:],
                    ['有\x00控制']+answers[1:],[None]+answers[1:]]:
            with self.subTest(first=bad[0]),self.assertRaises(ValueError):build.validate_answers(bad)

    def test_generation_is_offline_deterministic_and_compilable_without_vocabulary(self):
        with tempfile.TemporaryDirectory() as temporary:
            out=Path(temporary)
            subprocess.run(['python3',str(ROOT/'tools/build_content.py'),'--output-dir',str(out)],check=True,capture_output=True)
            for name in ('passport_content.h','passport_content.c'):
                self.assertEqual((out/name).read_bytes(),(ROOT/'main'/name).read_bytes())
            consumer=out/'consumer.c';consumer.write_text('''#include "passport_content.h"
#include <stdio.h>
int main(void) {
 if(p_answer_count!=384 || !p_answers[0][0] || !p_answers[p_answer_count-1][0]) return 1;
 printf("%u\\n",p_answer_count);return 0;
}
''')
            binary=out/'consumer'
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-I',str(out),str(consumer),str(out/'passport_content.c'),'-o',str(binary)],check=True,capture_output=True)
            self.assertEqual(subprocess.run([str(binary)],check=True,capture_output=True,text=True).stdout,'384\n')
            symbols=subprocess.run(['nm',str(binary)],check=True,capture_output=True,text=True).stdout
            self.assertNotRegex(symbols,r'\b_?p_words\b|\b_?p_word_count\b|\b_?p_catalog_id\b')

    def test_curated_tutorial_pool_matches_approved_positive_block(self):
        import hashlib
        import re
        catalog=json.loads((ROOT/'assets/content/answers.json').read_text())
        header=(ROOT/'main/passport_answers.h').read_text()
        count=int(re.search(r'P_FORTUNE_POSITIVE_COUNT (\d+)u',header)[1])
        self.assertEqual(count,115)
        digest=hashlib.sha256(('\n'.join(catalog[:count])+'\n').encode()).hexdigest()
        self.assertEqual(digest,'32eb3cd5e20260f24edb464c96ee0aa948c15cf542f3c74873b9dda8b48905ca')
        self.assertEqual(catalog[count],'时候未到')

    def test_production_assets_and_manifest_do_not_require_removed_dictionary(self):
        self.assertFalse((ROOT/'assets/content/cet4.json').exists())
        provenance=json.loads((ROOT/'assets/content/provenance.json').read_text())
        self.assertEqual(provenance['metrics']['word_count'],0)
        self.assertEqual(provenance['metrics']['answer_count'],384)
        self.assertEqual(provenance['catalog_id'],'0x00000000')

if __name__=='__main__':unittest.main()
