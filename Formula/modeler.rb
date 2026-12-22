class Modeler < Formula
  desc "Half-edge 3D mesh editor with UVs, modifiers and rigging"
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
    system(*bazel, "build", *args, "//modeler:modeler")
    bin.install "bazel-bin/modeler/modeler"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/modeler --help")
    system bin/"modeler", "--headless", "--frames", "1"
  end
end
