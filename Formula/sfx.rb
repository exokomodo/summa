class Sfx < Formula
  desc "Procedural sound effect synthesizer"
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
           "//sfx:sfx")
    bin.install "bazel-bin/sfx/sfx"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/sfx --help")
    system bin/"sfx", "--headless", "--frames", "1"
  end
end
