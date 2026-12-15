# =========================================================================================
#                         CITU THREE-ADDRESS CODE (TAC) IR
# =========================================================================================

FUNC_BEGIN main
    ALLOC_VAR, i, int32, _
    ASSIGN, 1, _, i
    ALLOC_VAR, sum, int32, _
    ASSIGN, 0, _, sum
    ALLOC_VAR, bonus, int32, _
    ADD, 2, 3, t0
    ASSIGN, t0, _, bonus
    ALLOC_VAR, step, int32, _
    ASSIGN, 0, _, step
L_LOOP_START_0:
    LTE, i, 5, t1
    JUMP_IF_FALSE, t1, _, L_LOOP_END_1
    MUL, i, 2, t2
    ADD, t2, bonus, t3
    ASSIGN, t3, _, step
    ADD, sum, step, t4
    ASSIGN, t4, _, sum
    ADD, i, 1, t5
    ASSIGN, t5, _, i
    JUMP, _, _, L_LOOP_START_0
L_LOOP_END_1:
    GT, sum, 40, t6
    JUMP_IF_FALSE, t6, _, L_ELSE_2
    PRINT, "Sum:", _, _
    PRINT, sum, _, _
    JUMP, _, _, L_IF_END_3
L_ELSE_2:
    PRINT, "Small", _, _
L_IF_END_3:
    RETURN, 0, _, _
FUNC_END main
