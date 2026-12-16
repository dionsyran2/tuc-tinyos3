
#include "tinyos.h"
#include "kernel_sched.h"
#include "kernel_proc.h"
#include "kernel_cc.h"

// FW Declaration
void sys_ThreadExit(int exitval);
void sys_Exit(int exitval);

/**
  @brief A wrapper that calls task() and passes in its arguments
**/

void thread_start() 
{
  int exitval;
  TCB *tcb = cur_thread();
  PTCB *ptcb = tcb->ptcb;
  
  exitval = ptcb->task(ptcb->argl, ptcb->args); // Call the thread's entry point, passing in the args
  sys_ThreadExit(exitval); // If the thread did not call ThreadExit, we do it instead
}


/**
 * @brief A Helper that finds the ptcb based off a tid
 */
PTCB *find_ptcb(Tid_t tid){
  if (tid == NOTHREAD) return NULL;

  PCB *curproc = CURPROC;
  rlnode* head = &curproc->thread_list;
  rlnode* curr = head->next;

  while (curr != head) {
    PTCB *ptcb = curr->ptcb;

    if ((Tid_t)ptcb == tid) {
      return ptcb;
    }

    curr = curr->next;
  }

  return NULL;
}

/** 
  @brief Create a new thread in the current process.
  */
Tid_t sys_CreateThread(Task task, int argl, void* args)
{
  if (task == NULL) return NOTHREAD;

  PCB *curproc = CURPROC;
  TCB *tcb = spawn_thread(curproc, thread_start);

  PTCB *ptcb = (PTCB*) malloc(sizeof(PTCB)); // Allocate a PTCB
  ptcb->refcount = 0;
  ptcb->thread_control_block = tcb;
  ptcb->process_control_block = curproc;
  ptcb->exitval = 0;
  ptcb->is_exited = 0;
  ptcb->is_detached = 0;
  ptcb->exit_condition = COND_INIT;
  ptcb->task = task;
  ptcb->argl = argl;
  ptcb->args = args;

  tcb->ptcb = ptcb;

  // Add thr thread to the list
  rlnode_init(&ptcb->thread_node, ptcb);
  rlist_push_back(&curproc->thread_list, &ptcb->thread_node);
  curproc->thread_count++;

  // Start the thread
  wakeup(tcb);

	return (Tid_t) ptcb;
}

/**
  @brief Return the Tid of the current thread.
 */
Tid_t sys_ThreadSelf()
{
	return (Tid_t) cur_thread()->ptcb;
}

/**
  @brief Join the given thread.
  */
int sys_ThreadJoin(Tid_t tid, int* exitval)
{
  // Check if its trying to join itself
  if (tid == sys_ThreadSelf()) return -1;

  // Check if it exists and is not detached
  PTCB *ptcb = find_ptcb(tid);
  if (ptcb == NULL || ptcb->is_detached) return -1;

  // Increase the refcount (prevent double frees)
  ptcb->refcount++;
  
  // Wait for it to exit
  while (!ptcb->is_exited) {
    kernel_wait(&ptcb->exit_condition, SCHED_USER);

    if (ptcb->is_detached) {
      ptcb->refcount--;
      return -1;
    }
  }

  // Save the exit code
  if (exitval != NULL) {
    *exitval = ptcb->exitval;
  }

  // Clean up the ptcb
  ptcb->refcount--;
  if (ptcb->refcount == 0) {
    rlist_remove(&ptcb->thread_node);
    
    free(ptcb);
  }

  return 0;
}

/**
  @brief Detach the given thread.
  */
int sys_ThreadDetach(Tid_t tid)
{
  PTCB *ptcb = find_ptcb(tid);
  if (ptcb == NULL) {
    return -1;
  }

  if (ptcb->is_exited && ptcb->refcount == 0) {
    // It has exited, therefore we must clean it up
    rlist_remove(&ptcb->thread_node);
    free(ptcb);
  } else {
    ptcb->is_detached = 1;
    kernel_broadcast(&ptcb->exit_condition);
  }

	return 0;
}

/**
  @brief Terminate the current thread.
  */
void sys_ThreadExit(int exitval)
{
  TCB *tcb = cur_thread();
  PCB *curproc = CURPROC;
  PTCB *ptcb = tcb->ptcb;

  // Mark the PTCB as exited
  ptcb->exitval = exitval;
  ptcb->is_exited = 1;

  // Broadcast the exit condition
  kernel_broadcast(&ptcb->exit_condition);

  // Decrease the thread count
  curproc->thread_count--;

  // If this is the main thread terminating
  // save its exit status
  if (tcb == curproc->main_thread) {
    curproc->exitval = exitval;
  }

  if (curproc->thread_count == 0) {
    // Since this is the last thread, call sys_Exit
    sys_Exit(curproc->exitval);
  } else {
    if (ptcb->is_detached) {
      // Remove this thread from the list
      rlist_remove(&ptcb->thread_node);

      // Free the ptcb
      free(ptcb);
    }
  }

  kernel_sleep(EXITED, SCHED_USER);
}

