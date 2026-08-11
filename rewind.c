/*
Author: davex
e-mail: efengeler@gmail.com
*/

#include "rewind.h"
#include "tools.h"
#include "menu.h"


int num_rwnd_states = 0;
int rwnd_state_size = 0;
int number_of_used_states = 0;
const int TOTAL_REWIND_MEMORY = 5*1024*1024; //reserves 5 MB for rewind states
const int SAFE_MEMORY_MARGIN = 1*1024*1024;//left for system to use
unsigned max_rewind_memory = 5*1024*1024;
int g_rwnd_period = 0;

struct rewind_state{
	int have_data;
	unsigned char *data;
	struct rewind_state *next;
	struct rewind_state *prev;
};

struct rewind_state *ptr_rewind_states, *prev_state, *next_state;

int get_used_rewind_states_number(){
//	int retVal = 0;
//	if(setting.rewind_enabled && ptr_rewind_states != NULL){
//		if(ptr_rewind_states->have_data){
//			retVal++;
//		}
//		struct rewind_state* act = ptr_rewind_states->next;
//		while(act != ptr_rewind_states){
//			if(act->have_data){
//				retVal++;
//			}
//			act = act->next;
//		}
//	}
//	return retVal;
//	printf("NUM STATES DIRECT: %d\n",retVal);
//	printf("NUM STATES VARIAB: %d\n\n",number_of_used_states);
	return number_of_used_states;
}

char* get_rewind_progress_bar(){
	int max = num_rwnd_states;
	int act = get_used_rewind_states_number();

	return get_progress_bar(max,act);
}

static void set_number_of_rewind_states(int *number_of_states);
static unsigned checkAvailableMemoryBiggestSingleChunk(void);

extern void rin_bootstage(int n, const char *info); // boot tracer (main.c)

void allocate_rewind_states(void){
	if(setting.rewind_enabled){
		struct rewind_state *created_state, *first_state;
		char dbg[64];
		int i;
		rin_bootstage(20,"alloc_rewind enter");
		rwnd_state_size = gb_save_state(NULL);  //declared in "gbcore/gb.h"
		rin_bootstage(21,"state size ok");
		set_number_of_rewind_states(&num_rwnd_states);
		// The budget above is based on a probe taken at boot; by now the
		// heap layout has changed (module size, loaded files, churn).
		// Re-probe and clamp so a real reserve is left over AFTER the
		// rewind buffer is allocated - running the heap dry here starves
		// everything that allocates later (zlib for saves, newlib printf
		// internals, menus) with crashes dependent on heap geometry.
		{
			unsigned avail = checkAvailableMemoryBiggestSingleChunk();
			unsigned reserve = 2u*SAFE_MEMORY_MARGIN;
			unsigned cost = rwnd_state_size + sizeof(struct rewind_state) + 32;
			int cap = (avail>reserve) ? (int)((avail-reserve)/cost) : 0;
			if (num_rwnd_states > cap)
				num_rwnd_states = cap;
		}
		sprintf(dbg,"n=%d sz=%d",num_rwnd_states,rwnd_state_size);
		rin_bootstage(22,dbg);
		{
			extern void savelog(const char*,int,int);
			savelog("rewind-plan", num_rwnd_states, rwnd_state_size);
		}
		//reserves first state
		created_state =  (struct rewind_state *)malloc( sizeof(struct rewind_state) );
		if(created_state)
			created_state->data = (byte *) malloc( rwnd_state_size);
		if(!created_state || !created_state->data){
			// no memory at all - run without rewind
			free(created_state);
			ptr_rewind_states = NULL;
			num_rwnd_states = 0;
			number_of_used_states = 0;
			rin_bootstage(23,"NO MEM - rewind off");
		}else{
			created_state->have_data = 0;
			first_state = created_state;
			prev_state = first_state;
			rin_bootstage(23,"first state ok");

			//reserves remaining states - stop early if the heap runs out
			for( i = 1; i< num_rwnd_states; i++){
				struct rewind_state *st = (struct rewind_state *)malloc( sizeof(struct rewind_state) );
				if(st)
					st->data = (byte *) malloc( rwnd_state_size);
				if(!st || !st->data){
					free(st);
					num_rwnd_states = i; // keep what we got
					break;
				}
				st->have_data = 0;
				st->prev = prev_state;
				prev_state->next = st;
				prev_state = st;
				created_state = st;
			}
			rin_bootstage(24,"all states ok");

		// Modern malloc LIES for large requests once the heap is full (a
		// wrapped bounds check hands out unbacked pointers), so neither
		// probes nor a single big test allocation can be trusted. Verify
		// the reserve in the honest size class: 32 SIMULTANEOUS 64KB
		// allocations (2MB total, and 64KB is the largest single chunk
		// zlib's deflate needs). Give rewind states back until that
		// verification passes.
		{
			void *tests[32];
			int got,k;
			for (;;){
				for (got=0; got<32; got++){
					tests[got]=malloc(65536);
					if (!tests[got])
						break;
				}
				for (k=0;k<got;k++)
					free(tests[k]);
				if (got==32 || num_rwnd_states<=0)
					break;
				for (k=0;k<32 && num_rwnd_states>0;k++){
					struct rewind_state *drop=prev_state;
					prev_state=drop->prev;
					free(drop->data);
					free(drop);
					num_rwnd_states--;
				}
				created_state=prev_state;
			}
			if (num_rwnd_states<=0){
				ptr_rewind_states=NULL;
				number_of_used_states=0;
			}
		}
		{
			extern void savelog(const char*,int,int);
			extern int gz_free_probe(void);
			savelog("rewind-done", num_rwnd_states, gz_free_probe());
		}

			//make list be circular
			created_state->next = first_state;
			first_state->prev = created_state;
			ptr_rewind_states = first_state;
			number_of_used_states = 0;
		}
	}

	// print_rewind_debug_info removed here: it prints to nowhere on
	// hardware and newlib's %f allocates internally - a landmine right
	// after the heap was filled with rewind states
	rin_bootstage(25,"alloc_rewind done");
}

static void set_number_of_rewind_states(int *number_of_states) {
	// real cost of one state: payload + list node + malloc overhead
	unsigned state_cost = rwnd_state_size + sizeof(struct rewind_state) + 32;

	switch (setting.rewind_limit_mode){
		case REWIND_MODE_LIMIT_MEMORY_AMOUNT:
			(*number_of_states) = (int) ( get_current_rewind_memory(setting) / state_cost );
			break;
		case REWIND_MODE_LIMIT_STATES_AMOUNT:{
			int max_states = (int) ( max_rewind_memory / state_cost );
			if(setting.rewind_always_use_max_states){
				(*number_of_states) = max_states;
			}else{
				(*number_of_states) = MIN(max_states,setting.rewind_user_max_states_ammount);
			}
		}
			break;
		default:
			break;
	}
	if ((*number_of_states) < 0)
		(*number_of_states) = 0;
}

void free_rewind_states(void){

	struct rewind_state *now_state;

	now_state = ptr_rewind_states;
	if(ptr_rewind_states){
        prev_state = now_state->prev;
        prev_state->next = NULL;

        while(1){
            if ( now_state == NULL)
                break;
            next_state = now_state->next;
            free(now_state->data );
            free(now_state);
            now_state = next_state;
        }
        ptr_rewind_states = NULL;
        number_of_used_states = 0;
	}
}


void save_rewind_state(void){

	if(!ptr_rewind_states)
		return;
	gb_save_state(ptr_rewind_states->data); //declared in "gbcore/gb.h"
	if(!ptr_rewind_states->have_data){
		number_of_used_states++;
	}
	ptr_rewind_states->have_data = 1;
	ptr_rewind_states = ptr_rewind_states->next;
}

int read_rewind_state(void){

	int ret_val = -999;
	if(!ptr_rewind_states)
		return ret_val;
	prev_state = ptr_rewind_states->prev;

	if (prev_state->have_data > 0 ){
		load_state_tmp( prev_state->data); //declarado en "saveload.h"
		prev_state->have_data = 0;
		number_of_used_states--;
		ptr_rewind_states = ptr_rewind_states->prev;
		ret_val = 1;
	}
	return ret_val;
}

//Papiex : Rewind extension

// Binary search for the biggest malloc'able chunk. The old version grew
// 1KB at a time until malloc failed - with the modern newlib heap (all
// free memory, ~40MB) that is tens of thousands of iterations, and it
// never terminates if malloc stops failing (unsigned wrap). Bounded
// search is instant and always terminates.
static unsigned checkAvailableMemoryBiggestSingleChunk(){
	unsigned lo = 0, hi = 64*1024*1024, mid;
	void* mem;
	while(lo + 1024 < hi){
		mid = lo + (hi-lo)/2;
		mem = malloc(mid);
		if(mem){
			free(mem);
			lo = mid;
		}else
			hi = mid;
	}
	return lo;
}

typedef struct head{
	void * mem;
	struct head* next;
} list;

list* list_alloc(){
	return calloc(1,sizeof(list));
}

void list_destroy(list** head){
	if(*head){
		list* iter = *head;
		while(iter){
			list* next = iter->next;
			free(iter->mem);
			free(iter);
			iter = next;
		}
		(*head) = NULL;
	}
}

list* list_add(list** head, void* mem){
	if(head && (*head)){
		list* elem = list_alloc();
		if(elem){
			elem->mem = mem;
			elem->next = (*head);
			(*head) = elem;
		}
		return (*head);
	}
	return NULL;
}

static unsigned checkAvailableMemoryMixedChunks(){
	unsigned retval = 0;
	void* mem = NULL;
	list* head = list_alloc();
	size_t size = 1024*512;
	int len = 0;

	while((mem = malloc(size))){
		if(!list_add(&head,mem)){
			free(mem);
			break;
		}
		else {
			len++;
		}
	}
	retval = len * size;
	list_destroy(&head);
	return retval;
}
#ifdef MAX_MEMORY_ESTIMATION

static int checkIfButtonRepressed(){
	int retVal = 0;
	ctrl_data_t paddata;
	sceCtrlPeekBufferPositive(&paddata, 1);
	if((paddata.buttons & PSP_CTRL_LEFT)
	   && (paddata.buttons & PSP_CTRL_START))
	{
		retVal = 1;
	}
	return retVal;
}

void test_available_memory(void){
	static int testNumber=0;
#define MSG_LEN 255
	static char tmp[MSG_LEN]={0};
	ctrl_data_t paddata;
	sceCtrlPeekBufferPositive(&paddata, 1);
	if(checkIfButtonRepressed()){
		unsigned availBiggest = checkAvailableMemoryBiggestSingleChunk();
        unsigned availMixed = checkAvailableMemoryMixedChunks();
		snprintf(tmp,MSG_LEN,"Mem:%d,big chunk: %d mb (%d kb);small:%d mb (%d kb)\n",
				 testNumber,byte2mb(availBiggest),byte2kb(availBiggest),byte2mb(availMixed),byte2kb(availMixed));
		printf(tmp);
		testNumber++;
		pgWaitVn(20);

	}
	pgPrintf(0,1,RGB(255,0,0),tmp);
}
#endif //MAX_MEMORY_ESTIMATION
unsigned establish_max_rewind_memory(void) {
    unsigned chunk = checkAvailableMemoryBiggestSingleChunk();
    // unsigned underflow here used to produce a ~4GB "budget" when less
    // than SAFE_MEMORY_MARGIN was free -> the allocation loop then ran
    // the heap dry and crashed on an unchecked malloc
    if (chunk <= (unsigned)SAFE_MEMORY_MARGIN)
        return 0;
    return chunk - SAFE_MEMORY_MARGIN;
}


unsigned get_current_rewind_memory(SETTING local) {
	unsigned retval;
	if(local.rewind_limit_mode == REWIND_MODE_LIMIT_MEMORY_AMOUNT){
		if(local.rewind_always_use_max_memory){
			retval = max_rewind_memory;
		}else{
			retval = MIN(local.rewind_user_max_memory_ammount,max_rewind_memory);
		}
	}else{//just informative estimation for displaying in menu
		retval = num_rwnd_states * (sizeof(struct rewind_state)+rwnd_state_size);
	}
    return retval;
}

void print_rewind_debug_info(SETTING local, char *info) {
	printf("\nINFO TYPE : %s\n",info);
	printf("\tGlobal current rewind memory    - get_current_rewind_memory()     : %d bytes / %d kb / %.1f mb\n",
	       get_current_rewind_memory(local),byte2kb(get_current_rewind_memory(local)),byte2mb_asFloat(get_current_rewind_memory(local)));
	printf("\tGlobal number of states         - num_rwnd_states                 : %d\n",num_rwnd_states);
	printf("\tGlobal state size               - rwnd_state_size                 : %d bytes / %d kb\n",rwnd_state_size,byte2kb(rwnd_state_size));
	printf("\tGlobal max avail. rewind memory - max_rewind_memory               : %d bytes / %d kb / %.1f mb\n",
	       max_rewind_memory,byte2kb(max_rewind_memory),byte2mb_asFloat(max_rewind_memory));
	printf("\tRewind : enabled                - rewind_enabled                  : %d\n",local.rewind_enabled);
	printf("\tRewind : limit mode             - rewind_limit_mode               : %s\n",local.rewind_limit_mode?"REWIND_MODE_LIMIT_STATES_AMOUNT":"REWIND_MODE_LIMIT_MEMORY_AMOUNT");
	printf("\tRewind : always use max states  - rewind_always_use_max_states    : %d\n",local.rewind_always_use_max_states);
	printf("\tRewind : user max states amount - rewind_user_max_states_ammount  : %d\n",local.rewind_user_max_states_ammount);
	printf("\tRewind : always use max memory  - rewind_always_use_max_memory    : %d\n",local.rewind_always_use_max_memory);
	printf("\tRewind : user max memory amount - rewind_user_max_memory_ammount  : %d bytes / %d kb / %.1f mb\n\n",
	       local.rewind_user_max_memory_ammount,byte2kb(local.rewind_user_max_memory_ammount),byte2mb_asFloat(local.rewind_user_max_memory_ammount));


}
