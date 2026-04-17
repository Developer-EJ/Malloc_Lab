/*
 * mm-naive.c - 가장 빠르지만 메모리 효율이 가장 낮은 malloc 패키지.
 *
 * 이 단순한 방식에서는 brk 포인터를 증가시키는 것만으로 블록을 할당한다.
 * 블록은 순수한 페이로드로만 구성되며, 헤더나 푸터가 없다.
 * 블록은 절대 합쳐지거나 재사용되지 않는다. realloc은
 * mm_malloc과 mm_free를 이용해 직접 구현된다.
 *
 * 학생 참고사항: 이 헤더 주석을 본인의 솔루션에 대한
 * 상위 수준 설명을 담은 헤더 주석으로 교체하세요.
 */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <string.h>

#include "mm.h"
#include "memlib.h"

/*********************************************************
 * 학생 참고사항: 다른 작업을 시작하기 전에, 아래 구조체에
 * 팀 정보를 먼저 입력해 주세요.
 ********************************************************/
team_t team = {
    /* 팀 이름 */
    "ateam",
    /* 첫 번째 멤버 이름 */
    "Harry Bovik",
    /* 첫 번째 멤버 이메일 */
    "bovik@cs.cmu.edu",
    /* 두 번째 멤버 이름 (없으면 빈칸) */
    "",
    /* 두 번째 멤버 이메일 (없으면 빈칸) */
    ""};


// =================== 매크로 ===================
/* 단일 워드(4) 또는 더블 워드(8) 정렬 */
#define ALIGNMENT 8

// block 크기 지정
#define WSIZE 4
#define DSIZE 8

// extend 단위
#define CHUNKSIZE 4096

/* ALIGNMENT의 가장 가까운 배수로 올림 */
#define ALIGN(size) (((size) + (ALIGNMENT - 1)) & ~0x7)

#define SIZE_T_SIZE (ALIGN(sizeof(size_t)))

#define MAX(x, y) (((x) > (y)) ? (x) : (y))
/* 헤더 / 푸터에 넣을 비트 계산. OR 연산자 사용 */ 
#define PACK(size, alloc) ((size) | (alloc))

/* 주소 p에서 크기와 할당 여부 필드를 읽는다. */
#define GET_SIZE(p)  (GET(p) & ~0x7) // 0x11...1000. 블록의 '크기만' 반환
#define GET_ALLOC(p) (GET(p) & 0x1)  // 할당 비트 검사. 1이면 할당됨을 의미한다.

/* GET / PUT : 주소 p 블록 읽기 / 적기 */ 
#define GET(p)      (*(unsigned int *)(p))
#define PUT(p, val) (*(unsigned int *)(p) = (val))

/* 블록 포인터 bp로 헤더와 푸터의 주소를 계산 */
#define HEADER_PTR(bp) ((char *)(bp) - WSIZE)
#define FOOTER_PTR(bp) ((char *)(bp) + GET_SIZE(HEADER_PTR(bp)) - DSIZE)

/* 블록 포인터 bp로 다음 블록과 이전 블록의 주소 계산*/
#define NEXT_BLOCK_PTR(bp) ((char *)(bp) + GET_SIZE(((char *)(bp) - WSIZE)))
// GET_SIZE(((char *)(bp) - DSIZE)) 로 이전 블록의 푸터에 접근 후 사이즈 계산
#define PREV_BLOCK_PTR(bp) ((char *)(bp) - GET_SIZE(((char *)(bp) - DSIZE)))

/* ====== 명시적 가용 리스트 전용 ====== */
// 포인터 읽기/쓰기
#define GET_PTR(p) (*(unsigned long *)(p))
#define PUT_PTR(p, val) (*(unsigned long *)(p) = (unsigned long)(val))

// free 블록 내 PRED/SUCC 접근
#define PRED_PTR(bp) ((char *)(bp))
#define SUCC_PTR(bp) ((char *)(bp) + DSIZE)

#define PRED_BLOCK(bp) (*(char **)(PRED_PTR(bp)))
#define SUCC_BLOCK(bp) (*(char **)(SUCC_PTR(bp)))

/* ====== 분리 가용 리스트 전용 ====== */
#define NUM_CLASSES 14

// ==============================================

/* 함수, 변수 선언 */
int mm_init(void);
void mm_free(void *ptr);
void* mm_coalesce(void *ptr);
void* extend_heap(size_t words);
void* find_fit(size_t size);
void place(void *ptr, size_t size);
void add_freelist(void *bp);
void remove_freelist(void *bp);
int  get_class(size_t size);

char *heap_pointer;
// char *free_list_ptr; explicit
char *seg_list_ptr[NUM_CLASSES];



/* mm_init - 새로운 힙 메모리를 초기화한다. */
int mm_init(void)
{
    // 힙 포인터 초기화
    if ((heap_pointer = mem_sbrk(4*WSIZE)) == (void *) -1) return -1;

    PUT(heap_pointer, PACK(0, 0)); // 패딩
    PUT(heap_pointer + WSIZE, PACK(DSIZE, 1)); // 프롤로그 헤더
    PUT(heap_pointer + 2*WSIZE, PACK(DSIZE, 1)); // 프롤로그 푸터
    PUT(heap_pointer + 3*WSIZE, PACK(0, 1)); // 에필로그 헤더

    heap_pointer += 2*WSIZE;  // 프롤로그 푸터 위치를 가리키도록 이동
    for (int i = 0; i < NUM_CLASSES; i++) {
        seg_list_ptr[i] = NULL;
    }
    if (extend_heap(CHUNKSIZE/WSIZE) == NULL) return -1;
    return 0;
}

/*
 * mm_malloc - brk 포인터를 증가시켜 블록을 할당한다.
 *     항상 정렬 크기의 배수인 블록을 할당한다.
 */
void *mm_malloc(size_t size)
{
    size_t asize; // 할당할 블록 크기 조정
    char *ptr;

    // 크기가 0이면 NULL 리턴
    if (size == 0) return NULL;

    // 정렬을 위해 할당할 블록 크기 조정
    if (size <= 2 * DSIZE) asize = 3 * DSIZE;
    else asize = DSIZE * ((size + DSIZE + (DSIZE -1)) / DSIZE);

    // 적합한 블록을 first fit 방식으로 탐색 후, 배치
    if ((ptr = find_fit(asize)) != NULL){
        place(ptr, asize);
        return ptr;
    }

    // 만약 적합한 블록을 찾지 못했으면 extend_heap
    // asize가 CHUNKSIZE보다 크면 asize만큼 확장
    size_t extendsize = (asize > CHUNKSIZE) ? asize : CHUNKSIZE;
    if ((ptr = extend_heap(extendsize / WSIZE)) == NULL) return NULL;
    place(ptr, asize);
    return ptr;
}

/* 각 class를 first fit으로 탐색. */
void *find_fit(size_t size) {
    // 1. 요청 크기에 맞는 클래스부터 시작
    int i = get_class(size);
    // 2. 가능한 클래스부터 올라가면서 탐색
    while (i < NUM_CLASSES){
        char* ptr = seg_list_ptr[i];
        // first-fit
        while (ptr != NULL) {
        if (GET_SIZE(HEADER_PTR(ptr)) >= size) return ptr;
        ptr = SUCC_BLOCK(ptr);
        }
        // 3. 없으면 다음 클래스로
        i++;
    }
    // 4. 끝까지 없으면 NULL
    return NULL;
}

/* ptr에 size만큼 할당 */
void place(void *ptr, size_t size){
    // 현재 블록의 크기
    size_t cur_size = GET_SIZE(HEADER_PTR(ptr));
    // 남는 공간의 크기
    size_t rest_size = cur_size - size;
    
    // 남는 공간이 최소 블록 크기 이상이면 split
    if ((rest_size) >= 3 * DSIZE) {
        remove_freelist(ptr);  // 헤더 수정 전에 제거 (원래 크기로 클래스 계산)
        // 앞부분: 요청 크기만큼 할당
        PUT(HEADER_PTR(ptr), PACK(size, 1));
        PUT(FOOTER_PTR(ptr), PACK(size, 1));
        // 뒷부분: 나머지를 새 free 블록으로
        void *next = NEXT_BLOCK_PTR(ptr);
        PUT(HEADER_PTR(next), PACK(rest_size, 0));
        PUT(FOOTER_PTR(next), PACK(rest_size, 0));
        add_freelist(next);
    } else {
        // 남는 공간이 너무 작으면 통째로 할당
        remove_freelist(ptr);
        PUT(HEADER_PTR(ptr), PACK(cur_size, 1));
        PUT(FOOTER_PTR(ptr), PACK(cur_size, 1));
    }
}

/* mm_free - 블럭의 할당 비트를 0으로 만들고, 양 옆 블록과 연결을 시도한다. */
void mm_free(void *ptr)
{
    // 1. 헤더와 푸터의 할당 비트를 0으로 만든다.
    char* header = HEADER_PTR(ptr);
    char* footer = FOOTER_PTR(ptr);
    // 할당 비트만 0으로 변경
    PUT(header, PACK(GET_SIZE(header), 0));
    PUT(footer, PACK(GET_SIZE(footer), 0));
    
    // 2. coalesce 시도
    mm_coalesce(ptr);
}

/* ptr 주소의 양 옆 메모리를 보고, 연결을 시도한다. */ 
void* mm_coalesce(void *ptr){
    // 이전/다음 블록 헤더 주소
    char* prev_head = HEADER_PTR(PREV_BLOCK_PTR(ptr));
    char* next_head = HEADER_PTR(NEXT_BLOCK_PTR(ptr));
    
    // 현재 블록 크기 저장
    size_t size = GET_SIZE(HEADER_PTR(ptr));

    // 이전/다음 블록 할당 여부
    unsigned int prev_alloc = GET_ALLOC(prev_head);
    unsigned int next_alloc = GET_ALLOC(next_head);

    // Case 1: 양 옆이 할당되어 있을 때
    if (prev_alloc == 1 && next_alloc == 1){
        add_freelist(ptr);
        return ptr;
    }
    // Case 2: next만 free
    if (prev_alloc == 1 && next_alloc == 0){
        remove_freelist(NEXT_BLOCK_PTR(ptr));
        size += GET_SIZE(next_head);
        PUT(HEADER_PTR(ptr), PACK(size, 0));
        PUT(FOOTER_PTR(ptr), PACK(size, 0));
        add_freelist(ptr);
        return ptr;
    }
   // Case 3: prev만 free
    if (!prev_alloc && next_alloc) {
        ptr = PREV_BLOCK_PTR(ptr); 
        remove_freelist(ptr);
        size += GET_SIZE(HEADER_PTR(ptr));
        PUT(HEADER_PTR(ptr), PACK(size, 0));
        PUT(FOOTER_PTR(ptr), PACK(size, 0));
        // 합산 한 새 크기의 free 블록을 리스트에 추가
        add_freelist(ptr);
        return ptr;
    }

    // Case 4: 양 옆 다 free
    else {
        remove_freelist(NEXT_BLOCK_PTR(ptr));
        ptr = PREV_BLOCK_PTR(ptr);  
        remove_freelist(ptr);
        size += GET_SIZE(HEADER_PTR(ptr)) + GET_SIZE(next_head);
        PUT(HEADER_PTR(ptr), PACK(size, 0));
        PUT(FOOTER_PTR(ptr), PACK(size, 0));  
        add_freelist(ptr);
        return ptr;
    }
}
/* 힙 크기를 늘리는 메서드. words만큼의 블록을 추가한다. */
void* extend_heap(size_t words){
    char *ptr;
    size_t size;

    // 정렬 - 홀수 워드면 +1 해서 짝수로 맞추기.
    size = (words % 2) ? (words + 1) * WSIZE : words * WSIZE;

    if ((ptr = mem_sbrk(size)) == (void *)-1)
        return NULL;

    // 새 free 블록 헤더/푸터 설정
    // 기존 에필로그를 덮어 씌운다.
    PUT(ptr - WSIZE, PACK(size, 0));
    PUT(ptr - WSIZE + size - WSIZE, PACK(size, 0));

    // 새 에필로그 헤더
    PUT(ptr - WSIZE + size, PACK(0, 1));

    // 이전 블록이 free였으면 합치기
    return mm_coalesce(ptr);
}

/*
 * mm_realloc - mm_malloc과 mm_free를 이용해 단순하게 구현된다.
 */
void *mm_realloc(void *ptr, size_t size)
{
    if (ptr == NULL) return mm_malloc(size);
    if (size == 0) { mm_free(ptr); return NULL; }

    // 요청 size 정렬 (explicit: PRED/SUCC 공간 필요로 최소 3*DSIZE)
    size_t asize;
    if (size <= 2 * DSIZE) asize = 3 * DSIZE;
    else asize = DSIZE * ((size + DSIZE + (DSIZE - 1)) / DSIZE);

    // 현재 블록의 크기
    size_t cur_size = GET_SIZE(HEADER_PTR(ptr));
    // 축소 요청이면 그냥 반환
    if (cur_size >= asize) return ptr;

    // 다음 블록 정보
    void *next_bp = NEXT_BLOCK_PTR(ptr);
    size_t next_size = GET_SIZE(HEADER_PTR(next_bp));
    int next_alloc = GET_ALLOC(HEADER_PTR(next_bp));

    // CASE 1: 다음 블록이 free이고 합쳐서 충분한 크기일 때
    if (next_alloc == 0 && cur_size + next_size >= asize) {
        size_t total = cur_size + next_size;
        // next를 free list에서 제거
        remove_freelist(next_bp);
        if (total - asize >= 3 * DSIZE) {
            // split: 앞부분 할당, 뒷부분 새 free 블록으로
            PUT(HEADER_PTR(ptr), PACK(asize, 1));
            PUT(FOOTER_PTR(ptr), PACK(asize, 1));
            void *split = NEXT_BLOCK_PTR(ptr);
            PUT(HEADER_PTR(split), PACK(total - asize, 0));
            PUT(FOOTER_PTR(split), PACK(total - asize, 0));
            add_freelist(split);
        } else {
            // 통째로 할당
            PUT(HEADER_PTR(ptr), PACK(total, 1));
            PUT(FOOTER_PTR(ptr), PACK(total, 1));
        }
        return ptr;
    }

    // CASE 2: 다음 블록이 에필로그라 힙을 확장해야 할 때
    if (next_size == 0) {
        size_t extend_size = asize - cur_size ;
        if (extend_heap(extend_size / WSIZE) == NULL) return NULL;

        // extend_heap 내부 coalesce가 새 블록을 free list에 추가했으므로 꺼냄
        next_bp = NEXT_BLOCK_PTR(ptr);
        size_t next_size_new = GET_SIZE(HEADER_PTR(next_bp));
        remove_freelist(next_bp);

        size_t total = cur_size + next_size_new;
        if (total - asize >= 3 * DSIZE) {
            PUT(HEADER_PTR(ptr), PACK(asize, 1));
            PUT(FOOTER_PTR(ptr), PACK(asize, 1));
            void *split = NEXT_BLOCK_PTR(ptr);
            PUT(HEADER_PTR(split), PACK(total - asize, 0));
            PUT(FOOTER_PTR(split), PACK(total - asize, 0));
            add_freelist(split);
        } else {
            PUT(HEADER_PTR(ptr), PACK(total, 1));
            PUT(FOOTER_PTR(ptr), PACK(total, 1));
        }
        return ptr;
    }

    // CASE 3: 다음 블록이 할당됨. 새 위치에 malloc 후 복사
    void *newptr = mm_malloc(size);
    if (newptr == NULL) return NULL;
    memcpy(newptr, ptr, cur_size - DSIZE);  // 페이로드만 복사
    mm_free(ptr);
    return newptr;
}

void add_freelist(void* ptr){
    // 1. 새로운 블록 주소 ptr의 SUCC, PRED 갱신
    SUCC_BLOCK(ptr) = seg_list_ptr[get_class(GET_SIZE(HEADER_PTR(ptr)))];
    PRED_BLOCK(ptr) = NULL;
    // 2. 이전 free_list_ptr의 PRED_BLOCK을 ptr로 갱신
    if (seg_list_ptr[get_class(GET_SIZE(HEADER_PTR(ptr)))] != NULL){
        PRED_BLOCK(seg_list_ptr[get_class(GET_SIZE(HEADER_PTR(ptr)))]) = ptr;
    }
    // 3. 새로운 free_list_ptr을 ptr로 갱신
    seg_list_ptr[get_class(GET_SIZE(HEADER_PTR(ptr)))] = ptr;
}

void remove_freelist(void *ptr) {
    if (PRED_BLOCK(ptr) != NULL)
        SUCC_BLOCK(PRED_BLOCK(ptr)) = SUCC_BLOCK(ptr);
    // 맨 앞 제거 시 헤드 갱신
    else
        seg_list_ptr[get_class(GET_SIZE(HEADER_PTR(ptr)))] = SUCC_BLOCK(ptr);  

    if (SUCC_BLOCK(ptr) != NULL)
        PRED_BLOCK(SUCC_BLOCK(ptr)) = PRED_BLOCK(ptr);
}

/* 블록 크기를 받아 해당 segregated list의 클래스 인덱스를 반환 */
int get_class(size_t size) {
    int i = 0;
    size_t boundary = 3 * DSIZE;   // 클래스 0 상한: 24바이트
    while (i < NUM_CLASSES - 1) {
        if (size <= boundary) return i;
        boundary = boundary * 2;            // 2배씩 증가
        i++;
    }
    return NUM_CLASSES - 1;        // 모든 상한을 넘으면 마지막 클래스
}