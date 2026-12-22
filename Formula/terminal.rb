class Terminal < Formula
  desc "VT100/xterm terminal emulator"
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
    system(*bazel, "build", *args, "//terminal:terminal")
    # The binary looks for its runtime assets in terminal.runfiles/_main/ next to
    # itself, laid out like the source tree.
    (libexec/"terminal.runfiles/_main/terminal").install "terminal/cartridge.scm"
    libexec.install "bazel-bin/terminal/terminal"
    bin.install_symlink libexec/"terminal"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/terminal --help")
    # Fails with "failed to open cartridge file" if the runfiles are missing.
    system bin/"terminal", "--cartridge", "--headless", "--frames", "1"
  end
end
