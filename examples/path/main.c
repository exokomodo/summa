#define SUMMA_PATH_IMPLEMENTATION
#include <summa/path/path.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    SummaPathBuffer buf = {0};

    (void)summa_path_clean("/srv/app/../app/./static//app.js", 33u, SUMMA_PATH_POSIX, &buf);
    printf("clean=%s\n", buf.data);
    summa_path_buffer_free(&buf);

    (void)summa_path_join("/srv/app", 8u, "assets/logo.png", 15u, SUMMA_PATH_POSIX, &buf);
    printf("join=%s\n", buf.data);
    summa_path_buffer_free(&buf);

    (void)summa_path_relative("/srv/app/static", 15u, "/srv/app/assets/logo.png", 24u, SUMMA_PATH_POSIX, &buf);
    printf("relative=%s\n", buf.data);
    summa_path_buffer_free(&buf);

    (void)summa_path_with_ext("src/main.c", 10u, "o", SUMMA_PATH_POSIX, &buf);
    printf("with_ext=%s\n", buf.data);
    summa_path_buffer_free(&buf);

    static const char* const PATHS[] = {"/var/log/http", "/var/log/auth"};
    (void)summa_path_common_prefix(PATHS, 2u, SUMMA_PATH_POSIX, &buf);
    printf("common=%s\n", buf.data);
    summa_path_buffer_free(&buf);

    SummaPathStatus ok_st = summa_path_join_safe("/srv/app", 8u, "a/../ok.txt", 11u, SUMMA_PATH_POSIX, &buf);
    printf("safe_ok=%s (%s)\n", summa_path_status_str(ok_st), ok_st == SUMMA_PATH_OK ? buf.data : "");
    summa_path_buffer_free(&buf);

    SummaPathStatus bad_st = summa_path_join_safe("/srv/app", 8u, "../../etc/passwd", 16u, SUMMA_PATH_POSIX, &buf);
    printf("safe_bad=%s\n", summa_path_status_str(bad_st));
    summa_path_buffer_free(&buf);
    return 0;
}
