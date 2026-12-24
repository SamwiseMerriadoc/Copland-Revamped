# Writes OUT_EXIT: the two exits of the library source SOURCE (the 68K exception exit with its once-per-process
# sets, and BlueBox68K_ExitToShellCleanup). Writes OUT_PORT: LeaveDeadStackPort(). test_r1_exit.c compiles both
# as they are.

# Sets ${out} to the text of SOURCE from the first `first` through the closing brace of the function `last`.
function(section out first last)
    file(READ "${SOURCE}" text)
    string(FIND "${text}" "${first}" begin)
    if(begin EQUAL -1)
        message(FATAL_ERROR "r1_exit_extract: no '${first}' in ${SOURCE}")
    endif()
    string(SUBSTRING "${text}" ${begin} -1 text)
    string(FIND "${text}" "${last}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "r1_exit_extract: no '${last}' in ${SOURCE}")
    endif()
    string(SUBSTRING "${text}" ${at} -1 tail)
    string(FIND "${tail}" "\n}\n" end)
    if(end EQUAL -1)
        message(FATAL_ERROR "r1_exit_extract: no end of '${last}' in ${SOURCE}")
    endif()
    math(EXPR length "${at} + ${end} + 3")
    string(SUBSTRING "${text}" 0 ${length} text)
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

section(exception_exit "enum { kExitProcessSlots" "static void BlueBox68KExceptionExit(OSStatus errorNumber)\n{")
section(shell_exit "void BlueBox68K_ExitToShellCleanup(void)\n{" "void BlueBox68K_ExitToShellCleanup(void)\n{")
file(WRITE "${OUT_EXIT}" "${exception_exit}\n${shell_exit}")
section(leave "__attribute__((noinline)) static void LeaveDeadStackPort(void)\n{" "static void LeaveDeadStackPort(void)\n{")
file(WRITE "${OUT_PORT}" "${leave}")
