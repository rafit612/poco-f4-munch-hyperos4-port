SKIPUNZIP=0
set_perm_recursive $MODPATH/system/vendor 0 0 0755 0644 u:object_r:same_process_hal_file:s0
ui_print "- OpenCL fix: stock 0502 libOpenCL/libCB/libllvm-qcom (lib + lib64)"
