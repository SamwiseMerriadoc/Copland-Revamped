# The seven own control panel programs that draw the custom icon (ID -16455) in their window header must import the
# Toolbox calls that do it. A program whose icon code is never reached (no call of poi_load: the compiler drops all of
# it, and the program then keeps its old drawing) lacks these imports, though it builds and its size hardly changes.
# Reads config/pef/canonical/<panel>.pef with pefdump. Run with -DPEFDUMP=<pefdump> -DDIR=<config/pef/canonical>.
set(panels AppearancePanel ControlStripPanel ExtensionsManager KeyboardPanel AppleMenuOptionsPanel DateTimePanel FileSyncPanel)
set(symbols Get1Resource NewIconSuite AddIconToSuite PlotIconSuite)
set(failed "")
foreach(panel ${panels})
    execute_process(COMMAND ${PEFDUMP} ${DIR}/${panel}.pef OUTPUT_VARIABLE out RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "pefdump cannot read ${DIR}/${panel}.pef")
    endif()
    foreach(sym ${symbols})
        if(NOT out MATCHES "[ ,]${sym}(,|\n|$)")
            string(APPEND failed "${panel}.pef does not import ${sym}\n")
        endif()
    endforeach()
endforeach()
if(NOT failed STREQUAL "")
    message(FATAL_ERROR "${failed}")
endif()
message(STATUS "all seven panel programs import the icon calls")
