/* PS4: C11 thread-specific storage on top of libkernel pthreads.
 *
 * The PacBrew musl fork takes pthreads from Sony's libkernel, but musl's own tss_set() writes
 * into musl's struct pthread via __pthread_self() (the %fs thread pointer belongs to libkernel
 * on PS4 -> memory corruption), and tss_get() is missing. OpenAL Soft uses these.
 * Linked before libc.a, so musl's versions are never pulled in. */
#include <threads.h>
#include <pthread.h>

_Static_assert(sizeof(tss_t) == sizeof(pthread_key_t), "tss_t must match pthread_key_t");

int tss_create(tss_t *key, tss_dtor_t dtor)
{
	return pthread_key_create((pthread_key_t *)key, dtor) ? thrd_error : thrd_success;
}

void tss_delete(tss_t key)
{
	pthread_key_delete((pthread_key_t)key);
}

int tss_set(tss_t key, void *val)
{
	return pthread_setspecific((pthread_key_t)key, val) ? thrd_error : thrd_success;
}

void *tss_get(tss_t key)
{
	return pthread_getspecific((pthread_key_t)key);
}
