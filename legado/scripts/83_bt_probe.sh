#!/bin/bash
M=/home/usuario/sgo-mnt-vendor
mkdir -p $M; mountpoint -q $M || mount -o loop,ro /home/usuario/sgo-lineage/img-gapps/vendor.img $M
ls $M/lib/modules | grep -i "bt\|blue\|hci\|hid"
modinfo $M/lib/modules/btusb.ko 2>/dev/null | grep -i "vermagic\|depends"
K=/home/usuario/sgo-kernel-build-01
ls $K/build | head; cat $K/build/include/generated/utsrelease.h 2>/dev/null; cat $K/build/include/config/kernel.release 2>/dev/null
for b in build build-090 build-binder build-joycon; do [ -f $K/$b/Module.symvers ] && echo "$b: $(wc -l < $K/$b/Module.symvers) simbolos; hci_register_dev=$(grep -w hci_register_dev $K/$b/Module.symvers)"; done
# CRCs que o kernel oficial exporta, vistos pelos modulos do vendor
python3 - <<'EOF'
import subprocess,glob,re,struct
want={"hci_alloc_dev","hci_free_dev","hci_register_dev","hci_unregister_dev","hci_recv_frame","kfree_skb","__alloc_skb","misc_register","misc_deregister","skb_put","skb_pull","skb_push","__wake_up","printk","module_layout","no_llseek","nonseekable_open","consume_skb","skb_queue_tail","skb_dequeue","skb_queue_purge","skb_queue_head","__kmalloc","kfree","kmem_cache_alloc_trace","kmalloc_caches","bt_err","hci_recv_diag","_raw_spin_lock_irqsave","_raw_spin_unlock_irqrestore","__init_waitqueue_head","schedule","finish_wait","prepare_to_wait","__might_fault","__arch_copy_to_user","__arch_copy_from_user","cancel_delayed_work_sync","delayed_work_timer_fn","init_timer_key","queue_delayed_work_on","system_wq","module_put","try_module_get","__module_get","debugfs_create_file","seq_read","single_open","single_release","seq_lseek","seq_printf","add_wait_queue","remove_wait_queue","default_wake_function","mutex_lock","mutex_unlock","__mutex_init","skb_copy_datagram_iter","copy_page_from_iter","_copy_from_iter","_copy_to_iter","__check_object_size","memdup_user","strlen","memcpy","memset","kmalloc_order_trace","__stack_chk_fail","__stack_chk_guard","__fentry__","wait_for_completion","complete"}
found={}
for ko in glob.glob("/home/usuario/sgo-mnt-vendor/lib/modules/*.ko"):
    try: out=subprocess.run(["modprobe","--dump-modversions",ko],capture_output=True,text=True).stdout
    except Exception: continue
    for line in out.splitlines():
        p=line.split()
        if len(p)==2 and p[1] in want: found[p[1]]=p[0]
for k in sorted(found): print("OFICIAL",found[k],k)
open("/tmp/official_crcs.txt","w").write("\n".join(f"{found[k]} {k}" for k in sorted(found)))
EOF
cp /tmp/official_crcs.txt /mnt/c/SGO_Work/ref/official_crcs.txt
