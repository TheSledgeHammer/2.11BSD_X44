/*
 * Copyright (c) 1990, 1993
 *	The Regents of the University of California.  All rights reserved.
 *
 * This code is derived from software contributed to Berkeley by
 * William Jolitz.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. All advertising materials mentioning features or use of this software
 *    must display the following acknowledgement:
 *	This product includes software developed by the University of
 *	California, Berkeley and its contributors.
 * 4. Neither the name of the University nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 *	from: @(#)locore.s	7.3 (Berkeley) 5/13/91
 *	from NetBSD: Id: locore.s,v 1.12 1993/05/27 16:44:13 cgd Exp
 * $FreeBSD$
 *      @(#)locore.s	8.3 (Berkeley) 9/23/93
 */

#include "assym.h"

#include <sys/errno.h>

#include <machine/asm.h>
#include <machine/intr.h>
#include <machine/psl.h>
#include <machine/pte.h>
#include <machine/trap.h>

/**********************************************************************/
/* Scheduling */
/*
 * The following primitives manipulate the run queues.  _whichqs tells which
 * of the 32 queues _qs have processes in them.  Setrunqueue puts processes
 * into queues, Remrq removes them from queues.  The running process is on
 * no queue, other processes are on a queue related to p->p_priority, divided
 * by 4 actually to shrink the 0-127 range of priorities into the 32 available
 * queues.
 */
		.globl	_C_LABEL(whichqs),_C_LABEL(qs)
		.globl	_C_LABEL(cnt),_C_LABEL(panic)
		.comm	_C_LABEL(noproc),4
		.comm	_C_LABEL(runrun),4

/*
 * When no processes are on the runq, Swtch branches to idle
 * to wait for something to come ready.
 */
ENTRY(idle)
		call	_C_LABEL(spllower)
		cmpl	$0,_C_LABEL(whichqs)
		jne		sw1
		hlt						# wait for interrupt
		jmp		idle

		ALIGN_TEXT
badsw:
		pushl	$sw0
		call	_C_LABEL(panic)
		/*NOTREACHED*/
sw0:
		.asciz	"cpu_switch"

/*
 * Swtch()
 */
ENTRY(cpu_switch)

		incl	_C_LABEL(cnt)+V_SWTCH

		/* switch to new process. first, save context as needed */

		movl	CPUVAR(CURPROC),%ecx

		/* if no process to save, don't bother */
		cmpl	$0,%ecx
		je		sw1

		movl	P_ADDR(%ecx),%ecx

		movl	(%esp),%eax							# Hardware registers
		movl	%eax, PCB_EIP(%ecx)
		movl	%ebx, PCB_EBX(%ecx)
		movl	%esp, PCB_ESP(%ecx)
		movl	%ebp, PCB_EBP(%ecx)
		movl	%esi, PCB_ESI(%ecx)
		movl	%edi, PCB_EDI(%ecx)

#ifdef NPX
		/* have we used fp, and need a save? */
		mov		CPUVAR(CURPROC),%eax
		cmp		%eax,_C_LABEL(npxproc)
		jne		1f
		pushl	%ecx								/* h/w bugs make saving complicated */
		leal	PCB_SAVEFPU(%ecx),%eax
		pushl	%eax
		call	_C_LABEL(npxsave)					/* do it in a big C function */
		popl	%eax
		popl	%ecx
1:
#endif

		movl	_C_LABEL(CMAP2),%eax				# save temporary map PTE
		movl	%eax,PCB_CMAP2(%ecx)				# in our context
		movl	$0,CPUVAR(CURPROC)					# out of process

		/* save is done, now choose a new process or idle */
sw1:
		movl	_C_LABEL(whichqs),%edi
2:
		cli
		bsfl	%edi,%eax							# find a full q
		jz		idle								# if none, idle

		btrl	%eax,%edi							# clear q full status
		jnb		2b									# if it was clear, look for another
		movl	%eax,%ebx							# save which one we are using

		shll	$3,%eax
		addl	$_C_LABEL(qs),%eax					# select q
		pushl	%eax
		call	_C_LABEL(getrq)
		movl	%eax,%esi

#ifdef	DIAGNOSTIC
		cmpl	%esi, %eax							# linked to self? (e.g. not on list)
		je	badsw								# not possible
#endif

		movl	%esi,%ecx					# unlink from front of process q
		pushl	%ecx
		call	_C_LABEL(remrq)

		cmpl	%ecx,%esi					# q empty
		je	3f
		btsl	%ebx,%edi							# nope, set to indicate full
3:
		movl	%edi,_C_LABEL(whichqs)				# update q status

		movl	$0, P_MD_WANT_RESCHED(%ecx)

#ifdef	DIAGNOSTIC
		cmpl	%eax,P_WCHAN(%ecx)
		jne		badsw
		cmpb	$SRUN,P_STAT(%ecx)
		jne		badsw
#endif
		pushl 	%ecx
		call	_C_LABEL(getrq)
		movl	%eax,%ecx
		movl	P_ADDR(%ecx),%edx
		movl	PCB_CR3(%edx),%ebx

		/* switch address space */
		movl	%ebx,%cr3

		/* restore context */
		movl	PCB_EBX(%edx), %ebx
		movl	PCB_ESP(%edx), %esp
		movl	PCB_EBP(%edx), %ebp
		movl	PCB_ESI(%edx), %esi
		movl	PCB_EDI(%edx), %edi
		movl	PCB_EIP(%edx), %eax
		movl	%eax, (%esp)

		movl	PCB_CMAP2(%edx),%eax				# get temporary map
		movl	%eax,CMAP2							# reload temporary map PTE

		movl	%ecx,CPUVAR(CURPROC)				# into next process
		movl	%edx,_C_LABEL(curpcb)

		movl	%edx,%eax							# return (1);
		ret

ENTRY(mvesp)
		movl	%esp,%eax
		ret

ENTRY(proc_trampoline)
		movl	$IPL_NONE,_C_LABEL(cpl)
		pushl	%ebx
		call	*%esi
		addl	$4,%esp
		INTRFASTEXIT

/*
 * savectx(pcb, altreturn)
 * Update pcb, saving current processor state and arranging
 * for alternate return ala longjmp in Xswitch if altreturn is true.
 */
ENTRY(savectx)
		movl	4(%esp), %ecx
		movw	_C_LABEL(cpl), %ax
		movw	%ax, PCB_IML(%ecx)
		movl	(%esp), %eax
		movl	%eax, PCB_EIP(%ecx)
		movl	%ebx, PCB_EBX(%ecx)
		movl	%esp, PCB_ESP(%ecx)
		movl	%ebp, PCB_EBP(%ecx)
		movl	%esi, PCB_ESI(%ecx)
		movl	%edi, PCB_EDI(%ecx)

#ifdef NPX
/*
 * If npxproc == NULL, then the npx h/w state is irrelevant and the
 * state had better already be in the pcb.  This is true for forks
 * but not for dumps (the old book-keeping with FP flags in the pcb
 * always lost for dumps because the dump pcb has 0 flags).
 *
 * If npxproc != NULL, then we have to save the npx h/w state to
 * npxproc's pcb and copy it to the requested pcb, or save to the
 * requested pcb and reload.  Copying is easier because we would
 * have to handle h/w bugs for reloading.  We used to lose the
 * parent's npx state for forks by forgetting to reload.
 */
		mov		_C_LABEL(npxproc),%eax
		testl	%eax,%eax
  		je		1f

		pushl	%ecx
		movl	P_ADDR(%eax),%eax
		leal	PCB_SAVEFPU(%eax),%eax
		pushl	%eax
		pushl	%eax
		call	_C_LABEL(npxsave)
		popl	%eax
		popl	%eax
		popl	%ecx

		pushl	%ecx
		pushl	$108+8*2						/* XXX h/w state size + padding */
		leal	PCB_SAVEFPU(%ecx),%ecx
		pushl	%ecx
		pushl	%eax
		call	_C_LABEL(bcopy)
		addl	$12,%esp
		popl	%ecx
1:
#endif

		movl	_C_LABEL(CMAP2), %edx					# save temporary map PTE
		movl	%edx, PCB_CMAP2(%ecx)			# in our context

		cmpl	$0, 8(%esp)
		je		1f
		movl	%esp, %edx						# relocate current sp relative to pcb
		subl	$_C_LABEL(proc0kstack), %edx	# (sp is relative to kstack):
		addl	%edx, %ecx						# pcb += sp - kstack;
		movl	%eax, (%ecx)					# write return pc at (relocated) sp@
		# this mess deals with replicating register state gcc hides
		movl	12(%esp),%eax
		movl	%eax,12(%ecx)
		movl	16(%esp),%eax
		movl	%eax,16(%ecx)
		movl	20(%esp),%eax
		movl	%eax,20(%ecx)
		movl	24(%esp),%eax
		movl	%eax,24(%ecx)
1:
		xorl	%eax, %eax						# return 0
		ret

 # To be done:
ENTRY(astoff)
		ret


/* Thread Scheduling */

		ALIGN_TEXT
badtsw:
		pushl	$tsw0
		call	_C_LABEL(panic)
		/*NOTREACHED*/
tsw0:
		.asciz	"thread_cpu_switch"

/*
 * int thread_cpu_switch(struct thread *oldtd)
 *
 * Saves outgoing thread context (if oldtd != NULL), selects the highest-priority
 * runnable thread from curproc->p_threadrq[0..31] using curproc->p_whichtqs,
 * dequeues it via thread_remrq(p, newtd), and switches stack/registers to it.
 */
ENTRY(thread_cpu_switch)
		movl	4(%esp), %ecx				# %ecx = oldtd

		/* Save outgoing thread context if oldtd != NULL */
		cmpl	$0, %ecx
		je		tsw1

		movl	TD_UTHREAD(%ecx), %ecx
		leal	UTD_PCB(%ecx), %ecx			# %ecx = &oldtd->td_uthread->utd_pcb

		movw	_C_LABEL(cpl), %ax			# save current interrupt priority level
		movw	%ax, PCB_IML(%ecx)

		movl	(%esp), %eax				# save return address (%eip)
		movl	%eax, PCB_EIP(%ecx)
		movl	%ebx, PCB_EBX(%ecx)
		movl	%esp, PCB_ESP(%ecx)
		movl	%ebp, PCB_EBP(%ecx)
		movl	%esi, PCB_ESI(%ecx)
		movl	%edi, PCB_EDI(%ecx)

		/* save is done, now choose a new thread or idle */
tsw1:
		movl	CPUVAR(CURPROC), %esi		# %esi = curproc (callee-saved)
		cmpl	$0, %esi
		je		badtsw

		cli
		movl	P_WHICHTQS(%esi), %edi		# %edi = curproc->p_whichtqs
		bsfl	%edi, %eax					# find lowest set bit (highest priority Q)
		jz		badtsw						# if no runnable threads, yield proc

		/* Compute &curproc->p_threadrq[which] and load TAILQ_FIRST into %ebx */
		shll	$3, %eax
		leal	P_THREADTQS(%esi, %eax), %eax
		movl	(%eax), %ebx				# %ebx = tqh_first (candidate newtd)
		cmpl	$0, %ebx
		je		badtsw

		/* Verify/fetch thread via thread_getrq(p, newtd) */
		pushl	%ebx						# arg2: struct thread *td
		pushl	%esi						# arg1: struct proc *p
		call	_C_LABEL(thread_getrq)
		addl	$8, %esp					# clean up 2 arguments
		movl	%eax, %ebx					# %ebx = verified newtd

		/* Unlink newtd from runqueue via thread_remrq(p, newtd) */
		pushl	%ebx						# arg2: struct thread *td
		pushl	%esi						# arg1: struct proc *p
		call	_C_LABEL(thread_remrq)
		addl	$8, %esp					# clean up 2 arguments

		/* Update curproc->p_curthread = newtd */
		movl	%ebx, P_CURTHREAD(%esi)

		/* Restore incoming thread context from newtd->td_uthread->utd_pcb */
		movl	TD_UTHREAD(%ebx), %edx
		leal	UTD_PCB(%edx), %edx			# %edx = &newtd->td_uthread->utd_pcb

		movl	PCB_EBX(%edx), %ebx
		movl	PCB_ESP(%edx), %esp
		movl	PCB_EBP(%edx), %ebp
		movl	PCB_ESI(%edx), %esi
		movl	PCB_EDI(%edx), %edi

		movl	PCB_EIP(%edx), %eax			# overwrite return address on new stack
		movl	%eax, (%esp)

		movw	PCB_IML(%edx), %ax			# restore interrupt priority level
		movw	%ax, _C_LABEL(cpl)

		sti
		movl	$1, %eax					# return 1 (for newly forked threads)
		ret

/*
 * int thread_savectx(struct thread *parent_td, struct thread *child_td)
 *
 * Snapshots parent_td's current CPU state into child_td->td_uthread->utd_pcb,
 * sets up child_td's stack pointer, and returns 0 in parent / 1 in child.
 */
ENTRY(thread_savectx)
		movl	4(%esp), %eax				# %eax = parent_td
		movl	8(%esp), %ecx				# %ecx = child_td

		movl	TD_UTHREAD(%ecx), %edx		# %edx = child_td->td_uthread
		leal	UTD_PCB(%edx), %edx			# %edx = &child_td->td_uthread->utd_pcb

		/* Save current interrupt mask & callee-saved registers */
		movw	_C_LABEL(cpl), %ax
		movw	%ax, PCB_IML(%edx)

		movl	(%esp), %eax				# return address (%eip)
		movl	%eax, PCB_EIP(%edx)
		movl	%ebx, PCB_EBX(%edx)
		movl	%ebp, PCB_EBP(%edx)
		movl	%esi, PCB_ESI(%edx)
		movl	%edi, PCB_EDI(%edx)

		/*
		 * Set up child's stack pointer at the top of child_td->td_stack,
		 * leaving space for the return address so 'ret' in thread_cpu_switch
		 * jumps straight back to the caller of thread_savectx with %eax = 1.
		 */
		movl	TD_STACK(%ecx), %eax		# base of child_td->td_stack
		addl	TD_STACKSIZE(%ecx), %eax	# top of child_td->td_stack
		subl	$16, %eax					# align and reserve return slot
		movl	PCB_EIP(%edx), %ebx			# put return %eip on child stack
		movl	%ebx, (%eax)
		movl	%eax, PCB_ESP(%edx)			# save child %esp

		/* Restore %ebx before returning 0 in parent */
		movl	PCB_EBX(%edx), %ebx
		xorl	%eax, %eax					# return 0 (parent)
		ret
