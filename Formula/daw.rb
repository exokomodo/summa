class Daw < Formula
  desc "Multi-track music sequencer with synths and a mixer"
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
           "//daw:daw")
    bin.install "bazel-bin/daw/daw"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/daw --help")
    system bin/"daw", "--headless", "--frames", "1"
  end
end
