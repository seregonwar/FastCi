"""python -m unittest discover -s tools/dashboard"""
import http.client
import json
import threading
import unittest
from unittest import mock

import dashboard

T = "2026-12-31T16:12:28.0445320Z "


def stats(hits, misses, miss_s, hit_s, remote=0, cache_dir="/c", **reasons):
    """The line `fastci stats --json` prints, with the formula of print_compiler_stats()."""
    avg = miss_s / misses if misses else 0
    return T + json.dumps({
        "cache_dir": cache_dir, "calls": 0, "hits": hits, "remote_hits": remote, "misses": misses,
        "uncacheable": sum(reasons.values()), "failed": 0, "hit_rate": 0, "miss_compile_s": miss_s,
        "uncacheable_compile_s": 0, "estimated_saved_s": max(0, avg * (hits + remote) - hit_s),
        "uncacheable_reasons": reasons})


class SavedTime(unittest.TestCase):
    def cache(self, *lines):
        return dashboard.parse_log("\n".join(lines))["caches"][0]

    def test_only_this_job_counts(self):
        # Before: 100 hits, 10 misses of 2 s. This job: 30 hits in 1.5 s, 10 misses of 4 s.
        c = self.cache(stats(100, 10, 20, 5, link=3), stats(120, 20, 60, 6.5, remote=10, link=5))
        self.assertAlmostEqual(c["saved_s"], 30 * 3 - 1.5)  # average miss over the cache is now 3 s
        self.assertEqual((c["hits"], c["remote_hits"], c["misses"], c["reasons"]), (20, 10, 10, {"link": 2}))

    def test_all_hits_use_the_older_misses(self):
        self.assertAlmostEqual(self.cache(stats(0, 10, 20, 0), stats(10, 10, 20, 1))["saved_s"], 19)

    def test_slower_hits_are_negative(self):
        self.assertAlmostEqual(self.cache(stats(10, 10, 20, 0), stats(11, 10, 20, 5))["saved_s"], -3)

    def test_no_new_hits_save_nothing(self):
        self.assertEqual(self.cache(stats(100, 10, 20, 5), stats(100, 20, 60, 5))["saved_s"], 0)

    def test_unknown_is_not_a_number(self):
        self.assertEqual(self.cache(stats(9, 1, 2, 1)), {"note": "single"})
        self.assertEqual(self.cache(stats(9, 1, 2, 1), stats(3, 1, 2, 1)), {"note": "reset"})
        self.assertIsNone(self.cache(stats(0, 0, 0, 0), stats(5, 0, 0, 1))["saved_s"])   # never saw a miss
        self.assertIsNone(self.cache(stats(5, 1, 1, 9), stats(50, 1, 1, 10))["saved_s"])  # clamped before

    def test_pipeline_line_and_total(self):
        job = dashboard.parse_log("\n".join([
            stats(0, 10, 20, 0),
            T + "FastCi [a [b]] PASS | wall=2.8ms saved=36.1ms | ok=1 cached=5 failed=0 skipped=2 | sc=33/1",
            stats(10, 10, 20, 1)]))
        self.assertAlmostEqual(job["saved_s"], 19.0361)
        self.assertEqual((job["pipelines"][0]["name"], job["pipelines"][0]["reused"]), ("a [b]", 5))

    def test_logs_without_numbers(self):
        self.assertFalse(dashboard.parse_log(T + "make all")["uses_fastci"])
        job = dashboard.parse_log(T + "Download action repository 'seregonwar/FastCi@v0.1.1' (SHA:5a87)")
        self.assertEqual((job["uses_fastci"], job["saved_s"]), (True, None))

    def test_bad_lines_are_ignored(self):
        good = stats(1, 1, 1, 0)
        for bad in (T + "\x1b[36;1m" + good[len(T):], T + '{"cache_dir":1}', T + '{"cache_dir":[}',
                    good.replace('"miss_compile_s": 1', '"miss_compile_s": NaN'),
                    good.replace('"hits": 1', '"hits": 1e999')):
            self.assertNotEqual(bad, good)
            self.assertEqual(dashboard.parse_log(bad)["caches"], [], bad)


class Http(unittest.TestCase):
    def setUp(self):
        self.server = dashboard.Server(("127.0.0.1", 0), dashboard.Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.gh = mock.patch.object(dashboard, "gh", side_effect=self.fake_gh).start()
        self.addCleanup(mock.patch.stopall)

    @staticmethod
    def fake_gh(*args, token=None):
        if args[:2] == ("auth", "token"):
            return f"token-of-{args[-1]}\n"
        return json.dumps([[{"full_name": f"{token}/repo", "private": False}]])

    def get(self, path, **headers):
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port)
        self.addCleanup(conn.close)
        conn.request("GET", path, headers={k.replace("_", "-"): v for k, v in headers.items()})
        res = conn.getresponse()
        return res.status, res.read()

    def test_each_account_uses_its_own_token(self):
        for login in ("one", "two"):
            status, body = self.get(f"/api/repos?account={login}")
            self.assertEqual((status, json.loads(body)[0]["name"]), (200, f"token-of-{login}/repo"))
        self.assertNotIn("switch", [a for c in self.gh.call_args_list for a in c.args])

    def test_other_origins_are_refused(self):
        self.assertEqual(self.get("/")[0], 200)
        for headers in ({"Host": "evil.example"}, {"Origin": "https://evil.example"}, {"Origin": "null"},
                        {"Sec_Fetch_Site": "cross-site"}, {"Sec_Fetch_Site": "same-site"}):
            self.assertEqual(self.get("/api/repos?account=one", **headers)[0], 403, headers)
        self.gh.assert_not_called()

    def test_bad_parameters_never_reach_gh(self):
        for query in ("repos?account=--help", "runs?account=a&repo=a/..&page=1", "runs?account=a&repo=a/b/c&page=1",
                      "runs?account=a&repo=a/b&page=0", "run?account=a&repo=a/b&id=1/../2", "repos"):
            self.assertEqual(self.get(f"/api/{query}")[0], 400, query)
        self.gh.assert_not_called()


if __name__ == "__main__":
    unittest.main()
