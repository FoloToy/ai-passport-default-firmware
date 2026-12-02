"""The fortune page only consumes measured motion."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[2]
class AnswerInterfaceTests(unittest.TestCase):
    def test_no_silent_draw_or_hold_only_release_entry_points(self):
        with tempfile.TemporaryDirectory() as temporary:
            obj=Path(temporary)/'answers.o'
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-I',str(ROOT/'main'),'-c',str(ROOT/'main/passport_answers.c'),'-o',str(obj)],check=True,capture_output=True)
            symbols=subprocess.run(['nm',str(obj)],check=True,capture_output=True,text=True).stdout
            self.assertNotRegex(symbols,r'\b_?p_answers_engine_(?:ask|release)\b')
            self.assertNotIn('release_voice',symbols)
            self.assertIn('p_fortune_advance',symbols)

if __name__=='__main__':unittest.main()
