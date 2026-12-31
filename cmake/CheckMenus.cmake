# Every menu of Trado and Casal gets the suite's style: they are opened only through trado::ui::menus::show, and the dialogs the plug-ins build
# are menus::Dialog (common/MenuLook.h). JUCE gives a menu opened any other way its own look, which only shows on screen, so it is checked here.
# Run by ctest: cmake -DROOT=<repo> -P cmake/CheckMenus.cmake
file(GLOB sources "${ROOT}/Source/*.h" "${ROOT}/Source/*.cpp" "${ROOT}/casal/src/*.h" "${ROOT}/casal/src/*.cpp" "${ROOT}/common/*.h" "${ROOT}/common/*.cpp")
list(LENGTH sources count)
if(count LESS 100)
    message(FATAL_ERROR "CheckMenus: only ${count} sources found under '${ROOT}'")
endif()

set(bad "")
foreach(path IN LISTS sources)
    if(path MATCHES "/common/MenuLook\\.h$")
        continue()
    endif()
    file(READ "${path}" text)
    if(text MATCHES "showMenuAsync|showWithOptionalCallback|[.>]showMenu *\\(|[.>]showAt *\\(")
        list(APPEND bad "${path}: opens a menu without menus::show")
    endif()
    # The unsaved-changes dialog has buttons only.
    if(NOT path MATCHES "/common/UnsavedDialog\\.h$" AND text MATCHES "(new +juce::AlertWindow|make_unique<juce::AlertWindow>) *\\(")
        list(APPEND bad "${path}: builds a juce::AlertWindow instead of menus::Dialog")
    endif()
endforeach()

if(bad)
    list(JOIN bad "\n  " lines)
    message(FATAL_ERROR "CheckMenus:\n  ${lines}")
endif()
