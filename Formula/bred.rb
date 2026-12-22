class Bred < Formula
  desc "Scheme-extensible text editor"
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
    system(*bazel, "build", *args, "//bred:bred")
    # The binary looks for its runtime assets in bred.runfiles/_main/ next to
    # itself, laid out like the source tree.
    (libexec/"bred.runfiles/_main/bred").install "bred/lisp"
    libexec.install "bazel-bin/bred/bred"
    bin.install_symlink libexec/"bred"
    system(*bazel, "shutdown")
  end

  test do
    assert_match "Usage", shell_output("#{bin}/bred --help")
    # Proves bred/lisp/ resolved: theme.scm defines this procedure.
    system bin/"bred", "--headless", "--no-init", "--eval",
           '(call-with-output-file "lisp.txt" (lambda (p) (write (procedure? bred/theme-preset-default!) p)))'
    assert_equal "#t", (testpath/"lisp.txt").read
  end
end
