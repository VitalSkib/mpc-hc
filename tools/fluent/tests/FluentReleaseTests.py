import importlib.util, unittest, tempfile, os, json, hashlib
import urllib.error
from unittest.mock import patch
from pathlib import Path

def module(name):
    root = next(parent for parent in Path(__file__).resolve().parents if (parent/'tools'/'fluent'/'project.json').is_file())
    p = root/'tools'/'fluent'/f'{name}.py'
    spec = importlib.util.spec_from_file_location(name, p)
    m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m

class Releases(unittest.TestCase):
    def test_cleanup_requires_published_replacement_and_preserves_new_branch_work(self):
        m = module('prune_legacy')
        deleted = []
        def request(url, method=None):
            if method == 'DELETE':
                deleted.append(url)
                return None
            if '/releases/tags/' in url:
                return {'id': 1, 'draft': False, 'prerelease': False,
                        'assets': [{'name': 'player-x64-setup.exe'}, {'name': 'manifest.json'}]}
            return {'object': {'sha': 'new-work'}}
        with self.assertRaises(ValueError): m.prune(request, 'api', m.OBSOLETE[-1])
        self.assertFalse(deleted)
        m.prune(request, 'api', 'fluent-2.8.4.10010')
        self.assertEqual(len(deleted), 8)
        self.assertFalse(any('/heads/' in url for url in deleted))
        def draft(url, method=None):
            if method == 'DELETE': self.fail('Draft replacement must not permit deletion')
            return {'draft': True, 'prerelease': False}
        with self.assertRaises(ValueError): m.prune(draft, 'api', 'fluent-2.8.4.10010')

    def test_cleanup_is_idempotent_when_legacy_releases_and_refs_are_absent(self):
        m = module('prune_legacy')
        def request(url, method=None):
            if '/releases/tags/fluent-2.8.5.10024' in url:
                return {'draft': False, 'prerelease': False,
                        'assets': [{'name': 'player-x64-setup.exe'}, {'name': 'manifest.json'}]}
            raise urllib.error.HTTPError(url, 404, 'Not Found', {}, None)
        m.prune(request, 'api', 'fluent-2.8.5.10024')

    def test_revisions_increase_across_workflow_counters(self):
        m = module('release_revision')
        self.assertEqual(m.next_revision(2,(2,8,4),'2.8.4.10010'),10011)
        self.assertEqual(m.next_revision(20,(2,8,4),'2.8.4.10010'),10020)
        self.assertEqual(m.next_revision(2,(2,8,5),'2.8.4.10010'),10002)
        self.assertEqual(m.next_revision(2,(2,8,4)),10002)
        with self.assertRaises(ValueError): m.next_revision(2,(2,8,4),'2.8.4.65535')
        with self.assertRaises(ValueError): m.next_revision(2,(2,8,4),'bad')
    def test_feed_uses_published_release_url(self):
        m = module('publish_release')
        calls = []
        def request(url, data=None, method=None, binary=False):
            calls.append((url, data, method))
            if url.endswith('/releases'):
                return {'id':1, 'upload_url':'https://uploads.github.com/test{?name}',
                        'html_url':'https://github.com/test/untagged-draft'}
            if url.endswith('/releases/1'):
                return {'html_url':'https://github.com/test/releases/tag/fluent-2.8.4.10001'}
            if '/git/ref/heads/' in url: return {'object':{'sha':'parent'}}
            if '/git/commits/parent' in url: return {'tree':{'sha':'tree'}}
            return {'sha':'object'}
        with tempfile.TemporaryDirectory() as temporary:
            previous = os.getcwd()
            try:
                os.chdir(temporary)
                root = Path('fluent-release'); root.mkdir()
                (root/'update.zip').write_bytes(b'fixture')
                (root/'setup.exe').write_bytes(b'MZfixture')
                setup_hash=hashlib.sha256(b'MZfixture').hexdigest()
                (root/'SHA256SUMS.txt').write_text(hashlib.sha256(b'fixture').hexdigest()+' update.zip\n'+setup_hash+' setup.exe')
                (root/'manifest.json').write_text(json.dumps({'product':'MPC-HC-Fluent',
                    'channel':'stable', 'version':'2.8.4.10001', 'source_commit':'source',
                    'upstream_tag':'2.8.4', 'source_url':'https://github.com/test/source',
                    'installer_name':'setup.exe','installer_sha256':setup_hash}))
                with patch.object(m, 'request', side_effect=request), patch.dict(os.environ,
                        {'PROMOTE_BASE':'', 'CANDIDATE_REF':'', 'GITHUB_STEP_SUMMARY':'summary.txt'}):
                    m.main()
                    count=len(calls)
                    (root/'setup.exe').write_bytes(b'MZtampered')
                    with self.assertRaises(ValueError): m.main()
                    self.assertEqual(len(calls),count,'Damaged installer must not create a release')
                feeds = [json.loads(data['content']) for url,data,method in calls
                         if url.endswith('/git/blobs') and 'release_url' in data['content']]
                self.assertEqual(feeds[0]['release_url'],
                    'https://github.com/test/releases/tag/fluent-2.8.4.10001')
            finally: os.chdir(previous)
    def test_channels_do_not_cross(self):
        m = module('prepare_upstream')
        rows = [{'tag_name':'9.0.0','draft':True,'prerelease':False},
                {'tag_name':'2.8.5.7','draft':False,'prerelease':True},
                {'tag_name':'2.8.4','draft':False,'prerelease':False}]
        self.assertEqual(m.select_release(rows,'stable')['tag_name'],'2.8.4')
        self.assertEqual(m.select_release(rows,'beta')['tag_name'],'2.8.5.7')
    def test_no_beta_is_not_stable(self):
        m = module('prepare_upstream')
        self.assertIsNone(m.select_release([{'draft':False,'prerelease':False}], 'beta'))
    def test_upstream_merge_normalizes_line_endings(self):
        m = module('prepare_upstream')
        calls=[]
        with patch.object(m, 'git', side_effect=lambda *args: calls.append(args) or ''):
            m.merge_upstream('upstream-commit')
        self.assertEqual(calls, [('merge','--no-ff','--no-edit','-Xrenormalize','upstream-commit')])
    def test_tags_are_refs_not_shell_or_paths(self):
        m = module('prepare_upstream')
        for value in ['2.8.4','2.8.4.17','v2.9.0-beta.1']:
            self.assertIsNotNone(m.TAG.fullmatch(value))
        for value in ['../../develop','--upload-pack=bad','2.8.4; echo bad','2.8.4/other','2.8.4\n']:
            self.assertIsNone(m.TAG.fullmatch(value))

if __name__ == '__main__': unittest.main()
