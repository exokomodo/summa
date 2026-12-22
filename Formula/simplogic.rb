class Simplogic < Formula
  desc "Interactive digital logic gate simulator"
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
    system(*bazel, "build", *args, "//simplogic:simplogic")
    # The binary looks for its runtime assets in simplogic.runfiles/_main/ next to
    # itself, laid out like the source tree.
    (libexec/"simplogic.runfiles/_main/simplogic").install ["simplogic/cartridges", "simplogic/lib"]
    libexec.install "bazel-bin/simplogic/simplogic"
    bin.install_symlink libexec/"simplogic"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/simplogic --help")
    # Fails with "Failed to locate simplogic cartridge" if the runfiles are missing.
    system bin/"simplogic", "--headless", "--frames", "1"
  end
end
