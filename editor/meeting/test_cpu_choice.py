"""Optional CPU integration test. Use the single-threaded rocket.sh environment."""

import resource
import sys
import time
import unittest

from rocket import MODEL, REPO, check_memory, one_worker


@unittest.skipUnless(__name__ == "__main__", "manual test with local Qwen weights")
class DecoderTests(unittest.TestCase):
    def test_incremental_and_full_context(self):
        with one_worker():
            check_memory()
            import cpu_choice as cpu
            import numpy as np

            model = cpu.load_model(REPO / "editor/build/omlx-models" / MODEL)
            path, tokenizer = model
            self.assertEqual(cpu._copied_continuations([1, 2, 3, 4, 5, 6], [1, 2, 3, 4, 5]), {6})
            self.assertEqual(cpu._copied_continuations([], [1, 2, 3] * 3), {1})
            self.assertEqual(cpu._copied_continuations([1, 2, 3, 4, 5, 6], [1, 2, 3, 4]), set())
            with self.assertRaises(ValueError):
                cpu.generate(model, "<|im_end|>")
            with self.assertRaises(ValueError):
                cpu.generate(model, " quiet" * 768)
            ids = tokenizer.encode("A crowd is heading for the").ids
            with cpu.safe_open(path, framework="numpy", device="cpu") as file:
                cache = np.empty((24, 2, 2, len(ids), 64), np.float32)
                check_memory()
                cpu._hidden(file, ids[:-1], cache)
                check_memory()
                incremental = cpu._hidden(file, ids[-1:], cache, len(ids) - 1)
                check_memory()
                complete = cpu._hidden(file, ids)
                np.testing.assert_allclose(incremental, complete, atol=2e-4, rtol=2e-4)
                self.assertEqual(cpu._next_token(file, incremental), cpu._next_token(file, complete))
                winner = cpu._next_token(file, complete)
                self.assertNotEqual(winner, cpu._next_token(file, complete, {winner}))

            start = time.monotonic()
            text, stats = cpu.generate(model, "Introduce yourself briefly as Ivo, a stagehand.",
                                       max_tokens=10, guard=check_memory)
            check_memory()
            self.assertTrue(text)
            self.assertNotIn("\n", text)
            self.assertLessEqual(stats["generated_tokens"], 10)
            self.assertNotIn("mlx.core", sys.modules)
            print(repr(text), stats, f"{time.monotonic()-start:.2f} s")
            if sys.platform == "darwin":
                print(f"Peak RSS {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024**2:.1f} MiB")


if __name__ == "__main__":
    unittest.main()
