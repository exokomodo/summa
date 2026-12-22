class Daybreak < Formula
  desc "Compiler for the Daybreak language that emits portable C23"
  homepage "https://github.com/exokomodo/summa"
  license "MIT-0"
  head "https://github.com/exokomodo/summa.git", branch: "main"

  depends_on "bazelisk" => :build

  def install
    # Outside buildpath: Bazel refuses caches inside the main repo.
    bazel = ["bazelisk", "--output_user_root=#{buildpath.parent}/bazel"]
    args = ["--config=release",
            "--disk_cache=#{HOMEBREW_CACHE}/summa-bazel-disk",
            "--repository_cache=#{HOMEBREW_CACHE}/summa-bazel-repo"]
    # Bazel's sandbox strips the environment Homebrew's Linux compiler shims need.
    args << "--repo_env=CC=#{which(ENV.cc, ORIGINAL_PATHS)}" if OS.linux?
    system(*bazel, "build", *args, "//daybreak:daybreak")
    bin.install "bazel-bin/daybreak/daybreak"
    system(*bazel, "shutdown")
  end

  test do
    (testpath/"hello.day").write <<~DAY
      fun main () int do
        (puts "hello")
        0
      end
    DAY
    system bin/"daybreak", "check", "hello.day"
    system bin/"daybreak", "emit", "hello.day", "-o", "hello.c"
    assert_match "main", (testpath/"hello.c").read
  end
end
