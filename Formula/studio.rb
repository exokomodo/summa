class Studio < Formula
  desc "Unified application and game suite"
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
    system(*bazel, "build", *args, "//studio:studio")
    # The binary looks for its runtime assets in studio.runfiles/_main/ next to
    # itself, laid out like the source tree.
    (libexec/"studio.runfiles/_main/bred").install "bred/lisp"
    libexec.install "bazel-bin/studio/studio"
    bin.install_symlink libexec/"studio"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Studio", shell_output("#{bin}/studio --help")
    # Studio's editor panes load bred's runtime from its runfiles.
    assert_path_exists libexec/"studio.runfiles/_main/bred/lisp/init.scm"
    system bin/"studio", "--headless", "--frames", "1"
  end
end
