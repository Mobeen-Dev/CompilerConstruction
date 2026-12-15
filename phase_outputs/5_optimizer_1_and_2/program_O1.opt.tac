# =========================================================================================
#                    CITU OPTIMIZED THREE-ADDRESS CODE (.opt.tac)
# =========================================================================================

FUNC_BEGIN main
    ALLOC_VAR, i, int32, _
    ASSIGN, 1, _, i
    ALLOC_VAR, sum, int32, _
    ASSIGN, 0, _, sum
    ALLOC_VAR, bonus, int32, _
    ASSIGN, 5, _, bonus
    ALLOC_VAR, step, int32, _
    ASSIGN, 0, _, step
L_LOOP_START_0:
    LTE, i, 5, t1
    JUMP_IF_FALSE, t1, _, L_LOOP_END_1
    ADD, i, i, t2
    ADD, t2, bonus, step
    ADD, sum, step, sum
    ADD, i, 1, i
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
