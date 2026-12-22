"""CPU-only checks for reading stack samples. No process is sampled."""
import struct
import tempfile
import unittest

import stacks

LOOP = "palladion::render::delegate::render_frames(...)"
JOB = "palladion::daemon::jobs::(anonymous namespace)::encode_job(...)"
ROW = "StripBuilder::Impl::process_row(...)"
BUILD = "StripBuilder::Impl::build(...)"


class StacksTest(unittest.TestCase):
    def test_a_pool_threads_work_and_the_job_threads_wait_share_a_stage(self):
        ms = 1_000_000
        by_thread = {
            1: [(0, 4*ms, True, 4*ms, [JOB]),  # before the loop
                (4*ms, 8*ms, True, 4*ms, ["SceneEvaluator::snapshot(...)", LOOP, JOB]),
                (8*ms, 12*ms, False, 1*ms, ["[libc.so.6]", BUILD, LOOP, JOB]),
                (12*ms, 16*ms, True, 1*ms, [ROW, BUILD, LOOP, JOB])],
            # Asleep when it is seen, though its clock grew by the short work it did in between.
            2: [(4*ms, 8*ms, False, 3*ms, ["[libc.so.6]", "ThreadPool::loop(int)"]), (12*ms, 16*ms, True, 1*ms, [ROW])],
            3: [(0, 4*ms, True, 4*ms, [ROW])],  # outside the loop: not counted
        }
        got = stacks.split(by_thread, drawn=2)
        self.assertEqual(got["loop_seconds"], .012)
        self.assertEqual(got["outside_loop_seconds"], {stacks.OTHER: .004})
        evaluate = got["stages"]["evaluate the scene"]
        self.assertEqual((evaluate["wall_ms_per_drawn"], evaluate["job_waits_ms_per_drawn"]), (2, 0))
        rows = got["stages"]["coverage: strip rows"]
        self.assertEqual((rows["wall_ms_per_drawn"], rows["cpu_ms_per_drawn"], rows["cpus"]), (2, 4, 2))
        self.assertEqual(got["stages"]["coverage: the rest of the build"]["job_waits_ms_per_drawn"], 2)
        self.assertEqual(got["stages"][stacks.OTHER]["cpu_ms_per_drawn"], 0)
        self.assertEqual(got["seen_running_over_cpu_clock"], 1.2)

    def test_more_specific_stages_win_over_their_callers(self):
        self.assertEqual(stacks.stage(["GpuResolve::record(...)", "FrameRenderer::submit(...)"]), "pack and upload the strips")
        self.assertEqual(stacks.stage(["[libc.so.6]", "FrameSlots::acquire()", "FrameRenderer::submit(...)"]),
                         "wait for a drawn frame")
        self.assertEqual(stacks.stage(["[libc.so.6]"]), stacks.OTHER)

    def test_cpu_is_the_growth_of_a_threads_own_clock(self):
        got = stacks.threads([(20, 7, 1, 1, (5, 9)), (10, 4, 1, 0, (5,)), (15, 100, 2, 1, (5,))], str)
        self.assertEqual(dict(got), {1: [(10, 20, True, 3, ["5", "8"])]})

    def test_the_program_is_found_by_name_below_a_drivers_own_mapping(self):
        lines = ["41a6b000-41a6d000 r-xs 00000000 00:01 6182    /memfd:/.glXXXXXX (deleted)",
                 "5bf5b551d000-5bf5b7845000 r--p 00000000 103:01 6211517    /b/release/bin/palladiond",
                 "5bf5b7845000-5bf5b99db000 r-xp 02327000 103:01 6211517    /b/release/bin/palladiond",
                 "7f0000000000-7f0000100000 r-xp 00000000 103:01 77    /lib/libc.so.6"]
        with tempfile.NamedTemporaryFile("w", suffix=".maps") as f:
            f.write("\n".join(lines))
            f.flush()
            got = stacks.Symbols(f.name, ("palladiond", "python3.12"), functions=[(0x2400000, "work()"), (0x2500000, "rest()")])
            with self.assertRaises(ValueError):
                stacks.Symbols(f.name, ("absent",))
        self.assertEqual((got.program, got.base), ("/b/release/bin/palladiond", 0x5bf5b551d000))
        self.assertEqual(got(0x5bf5b551d000 + 0x2400010), "work()")
        self.assertEqual(got(0x7f0000000010), "[libc.so.6]")
        self.assertEqual(got(0x10), "?")

    def test_a_sample_cut_off_at_the_end_is_dropped(self):
        whole = stacks.HEAD.pack(1, 2, 3, 2, 1) + struct.pack("<2Q", 10, 11)
        with tempfile.NamedTemporaryFile() as f:
            f.write(whole + whole[:-3])
            f.flush()
            self.assertEqual(stacks.read(f.name), [(1, 2, 3, 1, (10, 11))])
