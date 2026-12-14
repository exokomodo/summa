# Daybreak Language & Runtime Notes

Daybreak preserves the original syntax while emitting portable C23:

- Declarations: `import "mod.day"`, `importc "header.h"`, `type T struct|union|enum is ... end`,
  `let`/`mut`, and `fun name (p: T ...) RetType do ... end`.
- Expressions: prefix calls `(add a b)`, `(sub a b)`, `(mul a b)`, `(div a b)`, `(mod a b)`,
  `(eq a b)`, `(lt a b)`, `(gt a b)`, `(and ...)`, `(or ...)`, `(not x)`, struct literals `{T ...}`,
  heap allocation `new {T ...}`, array literals `[...]`, enum literals `#Enum.Variant`, and
  `match cond => arm ... (default) => arm end`.
- Summa Runtime Builtins: `db_list_new`, `db_list_push`, `db_list_get`, `db_list_len`, `db_list_free`,
  `db_str_concat`, `db_str_len`, `db_str_eq`, `db_dron_valid`, `db_dron_eval_sum`, `db_free`.
