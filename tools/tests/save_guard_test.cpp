// Tests for rex::filesystem::SaveGuard and the POSIX FileHandle. Only made-up files under /tmp.

#include <rex/filesystem.h>
#include <rex/filesystem/save_guard.h>

#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using rex::filesystem::FileAccess;
using rex::filesystem::FileError;
using rex::filesystem::FileHandle;
using rex::filesystem::SaveGuard;

static int failures = 0;
static int checks = 0;
#define CHECK(x)                                          \
  do {                                                    \
    ++checks;                                             \
    if (!(x)) {                                           \
      ++failures;                                         \
      std::printf("FAIL line %d: %s\n", __LINE__, #x);    \
    }                                                     \
  } while (0)

static const std::string kOld(150 * 1024, 'o');
static const std::string kNew(200 * 1024, 'n');

static fs::path root, content, guard_dir, save;

static void Put(const fs::path& p, const std::string& s) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary | std::ios::trunc) << s;
}
static std::string Get(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}
static fs::path Marker() { return guard_dir / "a.sav.writing"; }
static fs::path Copy() { return guard_dir / "a.sav.copy"; }

static void Reset() {
  fs::remove_all(root);
  content = root / "title" / "00000001" / "Check";
  guard_dir = root / "title" / "SaveGuard" / "00000001" / "Check";
  save = content / "a.sav";
  Put(save, kOld);
}
// A fresh instance stands for a new run of the app.
static std::shared_ptr<SaveGuard> Start() { return SaveGuard::Create(content, guard_dir); }

static std::unique_ptr<FileHandle> OpenWrite(const fs::path& p) {
  return FileHandle::OpenExisting(p, FileAccess::kGenericWrite);
}

static bool Write(FileHandle& f, size_t at, const std::string& s) {
  size_t n = 0;
  return f.Write(at, s.data(), s.size(), &n) && n == s.size();
}

// Kill the process at the Nth step.
static int steps_left = 0;
static void KillAtStep(const char* name) {
  if (--steps_left == 0) {
    std::printf("    killed at %s\n", name);
    std::fflush(stdout);
    _exit(42);
  }
}

// Rewrites the file in place the way the game would, with a step between each part.
static void SaveOnce(SaveGuard& g, const std::string& data) {
  int writer = 0;
  g.BeforeChange(save, &writer);
  auto f = OpenWrite(save);
  f->SetLength(0);
  KillAtStep("truncated");
  Write(*f, 0, data.substr(0, data.size() / 2));
  KillAtStep("half-written");
  Write(*f, data.size() / 2, data.substr(data.size() / 2));
  KillAtStep("all-written");
  f.reset();
  g.WriterClosed(save, &writer);
  g.Drain();
  // Let the background thread finish whatever it took.
  g.Drain();
}

// Runs fn in a child that dies at step n. False once n is past the last step.
template <typename Fn>
static bool KilledAt(int n, Fn fn) {
  std::fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    steps_left = n;
    SaveGuard::SetStepHook(KillAtStep);
    fn();
    _exit(0);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  CHECK(WIFEXITED(status) && (WEXITSTATUS(status) == 42 || WEXITSTATUS(status) == 0));
  return WEXITSTATUS(status) == 42;
}

static void Quiet(const std::string&) {}

static void TestInterruptedSave() {
  std::printf("interrupted save, every step\n");
  int points = 0;
  for (int n = 1;; ++n) {
    Reset();
    bool killed = KilledAt(n, [] { SaveOnce(*Start(), kNew); });
    Start()->Recover();
    std::string now = Get(save);
    // The new save counts only once its marker is gone, the last of nine steps.
    CHECK(now == (n < 9 ? kOld : kNew));
    CHECK(!fs::exists(Marker()));
    if (!killed) {
      CHECK(now == kNew);
      break;
    }
    ++points;
  }
  std::printf("  %d interruption points\n", points);
  CHECK(points == 9);
}

static void TestInterruptedRecovery() {
  std::printf("interrupted recovery, every step\n");
  int points = 0;
  for (int n = 1;; ++n) {
    Reset();
    CHECK(KilledAt(1, [] {
      auto g = Start();
      int w = 0;
      SaveGuard::SetStepHook(nullptr);
      g->BeforeChange(save, &w);
      Put(save, "half");
      _exit(42);
    }));
    bool killed = KilledAt(n, [] { Start()->Recover(); });
    CHECK(Get(save) == "half" || Get(save) == kOld);
    Start()->Recover();
    CHECK(Get(save) == kOld);
    CHECK(!fs::exists(Marker()));
    // Nothing of the guard's is left inside the content.
    CHECK(std::distance(fs::directory_iterator(content), fs::directory_iterator()) == 1);
    if (!killed) {
      break;
    }
    ++points;
  }
  std::printf("  %d interruption points\n", points);
}

static void TestSecondSave() {
  std::printf("second save interrupted keeps the first\n");
  Reset();
  SaveOnce(*Start(), kNew);
  CHECK(!fs::exists(Marker()));
  auto g = Start();
  int w = 0;
  g->BeforeChange(save, &w);
  Put(save, "half");
  Start()->Recover();
  CHECK(Get(save) == kNew);
}

static void TestIncompleteCopy() {
  std::printf("incomplete copy is not put back\n");
  for (int kind = 0; kind < 3; ++kind) {
    Reset();
    auto g = Start();
    int w = 0;
    g->BeforeChange(save, &w);
    Put(save, "newer data");
    if (kind == 0) {
      fs::resize_file(Copy(), fs::file_size(Copy()) - 1);
    } else if (kind == 1) {
      fs::resize_file(Copy(), 10);
    } else {
      std::string bytes = Get(Copy());
      bytes[100] ^= 1;
      Put(Copy(), bytes);
    }
    Start()->Recover();
    CHECK(Get(save) == "newer data");
    CHECK(!fs::exists(Marker()));
  }
}

static void TestFileHandleErrors() {
  std::printf("write errors\n");
  Reset();
  {
    auto full = OpenWrite("/dev/full");
    CHECK(full != nullptr);
    size_t n = 1;
    CHECK(!full->Write(0, "x", 1, &n));
    CHECK(n == 0);
    CHECK(full->last_error() == FileError::kDiskFull);
  }
  // A size limit gives a short write first, then an error: the real count comes back.
  signal(SIGXFSZ, SIG_IGN);
  rlimit old{};
  getrlimit(RLIMIT_FSIZE, &old);
  rlimit small{1000, old.rlim_max};
  setrlimit(RLIMIT_FSIZE, &small);
  Put(save, "");
  auto f = OpenWrite(save);
  std::string data(4000, 'z');
  size_t n = 0;
  bool ok = f->Write(0, data.data(), data.size(), &n);
  FileError error = f->last_error();
  bool grown = f->SetLength(5000);
  setrlimit(RLIMIT_FSIZE, &old);
  CHECK(!ok);
  CHECK(n == 1000);
  CHECK(error == FileError::kDiskFull);
  CHECK(!grown);
  CHECK(f->Write(0, data.data(), data.size(), &n) && n == data.size());
  CHECK(f->last_error() == FileError::kNone);
  CHECK(f->Flush());
}

static void TestFailedWrite() {
  std::printf("failed write keeps the copy\n");
  Reset();
  auto g = Start();
  int w = 0;
  g->BeforeChange(save, &w);
  Put(save, "half");
  g->ChangeFailed(save, true);
  g->WriterClosed(save, &w);
  g->Drain();
  CHECK(fs::exists(Marker()));
  CHECK(g->FlushAll() == SaveGuard::Result::kDiskFull);
  CHECK(g->Flush(save) == SaveGuard::Result::kDiskFull);
  CHECK(fs::exists(Marker()));

  // Trying again must not replace the good copy with the half file.
  int w2 = 0;
  g->BeforeChange(save, &w2);
  g->ChangeFailed(save, false);
  g->WriterClosed(save, &w2);
  g->Drain();
  Start()->Recover();
  CHECK(Get(save) == kOld);

  std::printf("failed write, then a good one\n");
  Reset();
  g = Start();
  g->BeforeChange(save, &w);
  Put(save, "half");
  g->ChangeFailed(save, true);
  g->WriterClosed(save, &w);
  SaveOnce(*g, kNew);
  CHECK(!fs::exists(Marker()));
  CHECK(g->FlushAll() == SaveGuard::Result::kOk);
  Start()->Recover();
  CHECK(Get(save) == kNew);
}

static void TestNoCopyPossible() {
  std::printf("copy cannot be made: the save still works\n");
  Reset();
  Put(guard_dir.parent_path().parent_path(), "a file where a directory should be");
  SaveOnce(*Start(), kNew);
  CHECK(Get(save) == kNew);
  Start()->Recover();
  CHECK(Get(save) == kNew);
}

static void TestDelete() {
  std::printf("deliberate delete\n");
  Reset();
  auto g = Start();
  int w = 0;
  g->BeforeChange(save, &w);
  Put(save, "half");
  g->ChangeFailed(save, false);
  g->WriterClosed(save, &w);
  g->Deleted(save);
  fs::remove(save);
  CHECK(!fs::exists(Marker()) && !fs::exists(Copy()));
  Start()->Recover();
  CHECK(!fs::exists(save));

  // A directory, then the whole content.
  for (bool whole : {false, true}) {
    Reset();
    fs::path nested = content / "dir" / "b.sav";
    Put(nested, kOld);
    g = Start();
    g->BeforeChange(nested, &w);
    g->BeforeChange(save, &w);
    g->Deleted(whole ? content : content / "dir");
    fs::remove_all(whole ? content : content / "dir");
    Start()->Recover();
    CHECK(!fs::exists(nested));
    CHECK(whole ? !fs::exists(save) : fs::exists(save));
    CHECK(whole == !fs::exists(guard_dir));
  }
}

static void TestFlushWithoutClose() {
  std::printf("flush without close\n");
  Reset();
  KilledAt(1000, [] {
    auto g = Start();
    int w = 0;
    g->BeforeChange(save, &w);
    Put(save, kNew);
    if (g->Flush(save) != SaveGuard::Result::kOk) _exit(1);
    _exit(0);
  });
  Start()->Recover();
  CHECK(Get(save) == kNew);

  Reset();
  KilledAt(1000, [] {
    auto g = Start();
    int w = 0;
    g->BeforeChange(save, &w);
    Put(save, kNew);
    g->FlushAll();
    _exit(0);
  });
  Start()->Recover();
  CHECK(Get(save) == kNew);

  std::printf("writing on after a flush, then killed\n");
  Reset();
  KilledAt(1000, [] {
    auto g = Start();
    int w = 0;
    g->BeforeChange(save, &w);
    Put(save, "first part");
    g->Flush(save);
    g->BeforeChange(save, &w);
    Put(save, "first part and hal");
    _exit(0);
  });
  Start()->Recover();
  // Never "first part" as the good copy: back to the save from before.
  CHECK(Get(save) == kOld);

  std::printf("killed with the file open and not flushed\n");
  Reset();
  KilledAt(1000, [] {
    auto g = Start();
    int w = 0;
    g->BeforeChange(save, &w);
    Put(save, kNew);
    _exit(0);
  });
  Start()->Recover();
  CHECK(Get(save) == kOld);
}

static void TestWritersAndEdges() {
  std::printf("two writers, truncate without a handle, new files\n");
  Reset();
  auto g = Start();
  int a = 0, b = 0;
  g->BeforeChange(save, &a);
  g->BeforeChange(save, &b);
  g->WriterClosed(save, &a);
  g->Drain();
  CHECK(fs::exists(Marker()));
  // Opening the content again does not touch a file still being written.
  Put(save, "busy");
  g->Recover();
  CHECK(Get(save) == "busy");
  g->WriterClosed(save, &b);
  g->Drain();
  CHECK(!fs::exists(Marker()));

  // The background thread alone clears the marker.
  g->BeforeChange(save, &a);
  g->WriterClosed(save, &a);
  for (int i = 0; i < 200 && fs::exists(Marker()); ++i) usleep(10000);
  CHECK(!fs::exists(Marker()));

  g->BeforeChange(save, nullptr);  // truncated by the open itself
  g->WriterClosed(save, &a);
  g->Drain();
  CHECK(!fs::exists(Marker()));

  fs::path fresh = content / "new.sav";
  Put(fresh, "");
  g->BeforeChange(fresh, &a);
  Put(fresh, "some");
  g->BeforeChange(fresh, &a);
  CHECK(!fs::exists(guard_dir / "new.sav.copy"));
  CHECK(!fs::exists(guard_dir / "new.sav.writing"));

  g->BeforeChange(root / "elsewhere", &a);
  CHECK(!fs::exists(guard_dir / ".."  / "elsewhere.copy"));

  Reset();
  auto shared = SaveGuard::ForContent(content);
  CHECK(shared == SaveGuard::ForContent(content));
  shared->BeforeChange(save, &a);
  CHECK(fs::exists(Marker()) && fs::exists(Copy()));
}

int main() {
  char dir[] = "/tmp/save_guard_test.XXXXXX";
  if (!mkdtemp(dir)) return 2;
  root = fs::path(dir) / "root";

  SaveGuard::SetLog(Quiet);
  TestInterruptedSave();
  TestInterruptedRecovery();
  TestSecondSave();
  TestIncompleteCopy();
  TestFileHandleErrors();
  TestFailedWrite();
  TestNoCopyPossible();
  TestDelete();
  TestFlushWithoutClose();
  TestWritersAndEdges();

  fs::remove_all(dir);
  std::printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
