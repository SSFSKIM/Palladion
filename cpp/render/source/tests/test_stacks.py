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
            1: [(0, 4*ms, 4*ms, [JOB]),  # before the loop
                (4*ms, 8*ms, 4*ms, ["SceneEvaluator::snapshot(...)", LOOP, JOB]),
                (8*ms, 12*ms, 1*ms, ["[libc.so.6]", BUILD, LOOP, JOB]),
                (12*ms, 16*ms, 1*ms, [ROW, BUILD, LOOP, JOB])],
            2: [(4*ms, 8*ms, 0, ["[libc.so.6]", "ThreadPool::loop(int)"]), (8*ms, 12*ms, 4*ms, [ROW])],
            3: [(0, 4*ms, 4*ms, [ROW])],  # outside the loop: not counted
        }
        got = stacks.split(by_thread, drawn=2)
        self.assertEqual(got["loop_seconds"], .012)
        self.assertEqual(got["outside_loop_seconds"], {stacks.OTHER: .004})
        evaluate = got["stages"]["evaluate the scene"]
        self.assertEqual((evaluate["wall_ms_per_drawn"], evaluate["job_waits_ms_per_drawn"]), (2, 0))
        rows = got["stages"]["coverage: strip rows"]
        self.assertEqual((rows["wall_ms_per_drawn"], rows["cpu_ms_per_drawn"], rows["cpus"]), (2, 2.5, 1.25))
        self.assertEqual(got["stages"]["coverage: the rest of the build"]["job_waits_ms_per_drawn"], 1.5)

    def test_more_specific_stages_win_over_their_callers(self):
        self.assertEqual(stacks.stage(["GpuResolve::record(...)", "FrameRenderer::submit(...)"]), "pack and upload the strips")
        self.assertEqual(stacks.stage(["[libc.so.6]", "FrameSlots::acquire()", "FrameRenderer::submit(...)"]),
                         "wait for a drawn frame")
        self.assertEqual(stacks.stage(["[libc.so.6]"]), stacks.OTHER)

    def test_cpu_is_the_growth_of_a_threads_own_clock(self):
        got = stacks.threads([(20, 7, 1, (5, 9)), (10, 4, 1, (5,)), (15, 100, 2, (5,))], str)
        self.assertEqual(dict(got), {1: [(10, 20, 3, ["5", "8"])]})

    def test_a_sample_cut_off_at_the_end_is_dropped(self):
        whole = stacks.HEAD.pack(1, 2, 3, 2) + struct.pack("<2Q", 10, 11)
        with tempfile.NamedTemporaryFile() as f:
            f.write(whole + whole[:-3])
            f.flush()
            self.assertEqual(stacks.read(f.name), [(1, 2, 3, (10, 11))])
