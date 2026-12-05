import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopActorParentRetrySourceTest(unittest.TestCase):
    def test_due_retry_evicts_only_its_rejection_before_bind(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static bool host_coop_actor_parent_bind(")
        end = source.index(
            "static void host_coop_runtime_identity_update_scene(", start
        )
        bind = source[start:end]
        cached = bind.index("bluewake_coop_actor_parent_rejection_cached(")
        retry_due = bind.index("bluewake_coop_actor_parent_rejection_retry_due(")
        forget = bind.index("bluewake_coop_actor_parent_rejection_forget(")
        attempt = bind.index("if (bluewake_coop_actor_parent_bind(")

        self.assertLess(cached, retry_due)
        self.assertLess(retry_due, forget)
        self.assertLess(forget, attempt)
        self.assertIn("if (!bluewake_coop_actor_parent_rejection_retry_due(", bind)


if __name__ == "__main__":
    unittest.main()
