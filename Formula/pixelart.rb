class Pixelart < Formula
  desc "Multi-layer sprite and pixel art editor"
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
           "//pixelart:pixelart")
    bin.install "bazel-bin/pixelart/pixelart"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/pixelart --help")
    system bin/"pixelart", "--headless", "--frames", "1"
  end
end
