/* PS4: __cxa_thread_atexit_impl for C++ thread_local destructors.
 *
 * libc++abi references __cxa_thread_atexit_impl weakly (a glibc hook) and falls back to its own
 * code when it is NULL. But a weak undefined symbol still ends up in the dynamic symbol table,
 * and create-fself refuses it ("missing library for symbol"); lld 18 has no
 * -z nodynamic-undefined-weak. Sony's libc.sprx exports one, but we use static musl, not Sony's
 * libc, so we provide our own: a per-thread list of destructors on a libkernel pthread key.
 *
 * Destructors of the main thread's thread_locals are not run at exit() (glibc does run them);
 * the app exits via sceSystemServiceLoadExec, so nothing relies on that. */
#include <pthread.h>
#include <stdlib.h>

struct tl_dtor {
	void (*fn)(void *);
	void *obj;
	struct tl_dtor *next;
};

static pthread_key_t tl_key;
static pthread_once_t tl_once = PTHREAD_ONCE_INIT;

static void tl_run(void *head)
{
	/* The key is already NULL for this thread here. Destructors may register new
	 * thread_locals; those set the key again and libkernel calls us again. */
	struct tl_dtor *d = head;
	while (d) {
		struct tl_dtor *next = d->next;
		d->fn(d->obj);
		free(d);
		d = next;
	}
}

static void tl_init(void)
{
	pthread_key_create(&tl_key, tl_run);
}

int __cxa_thread_atexit_impl(void (*fn)(void *), void *obj, void *dso_symbol)
{
	(void)dso_symbol;
	pthread_once(&tl_once, tl_init);
	struct tl_dtor *d = malloc(sizeof(*d));
	if (!d)
		return -1;
	d->fn = fn;
	d->obj = obj;
	d->next = pthread_getspecific(tl_key); /* LIFO: last constructed, first destroyed */
	pthread_setspecific(tl_key, d);
	return 0;
}
