class Daybreak < Formula
  desc "Compiler for the Daybreak language that emits portable C23"
  homepage "https://github.com/exokomodo/summa"
  license "MIT-0"
  head "https://github.com/exokomodo/summa.git", branch: "main"

  depends_on "bazelisk" => :build

  def install
    # Outside buildpath: Bazel refuses caches inside the main repo.
    bazel = ["bazelisk", "--output_user_root=#{buildpath.parent}/bazel"]
    system(*bazel, "build", "--config=release",
           "--disk_cache=#{HOMEBREW_CACHE}/summa-bazel-disk",
           "--repository_cache=#{HOMEBREW_CACHE}/summa-bazel-repo",
           "//daybreak:daybreak")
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
