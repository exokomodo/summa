class Spitball < Formula
  desc "Interactive 3D rigid-body physics sandbox"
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
    system(*bazel, "build", *args, "//spitball:sandbox")
    # The binary looks for its runtime assets in sandbox.runfiles/_main/ next to
    # itself, laid out like the source tree.
    (libexec/"sandbox.runfiles/_main/spitball").install ["spitball/cartridges", "spitball/lib"]
    libexec.install "bazel-bin/spitball/sandbox"
    bin.install_symlink libexec/"sandbox" => "spitball"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/spitball --help")
    # Fails with "Failed to locate spitball sandbox cartridge" if the runfiles are missing.
    system bin/"spitball", "--headless", "--frames", "1"
  end
end
