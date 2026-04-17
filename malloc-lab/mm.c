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
#define MAX(x, y) (((x) > (y)) ? (x) : (y))

/* ALIGNMENT의 가장 가까운 배수로 올림 */
#define ALIGN(size) (((size) + (ALIGNMENT - 1)) & ~0x7)

#define SIZE_T_SIZE (ALIGN(sizeof(size_t)))

/* 헤더 / 푸터에 넣을 비트 계산. OR 연산자 사용 */ 
#define PACK(size, alloc) ((size) | (alloc))

/* 주소 p에서 크기와 할당 여부 필드를 읽는다. */
#define GET_SIZE(p)  (GET(p) & ~0x7) // 0x11...1000. 블록의 '크기만' 반환
#define GET_ALLOC(p) (GET(p) & 0x1)  // 할당 비트 검사. 1이면 할당됨을 의미한다.

/* 이전 블록 할당 여부 검사 */
#define GET_PREV_ALLOC(p)   (GET(p) & 0x2)
#define SET_PREV_ALLOC(p)   (PUT(p, GET(p) | 0x2))
#define CLEAR_PREV_ALLOC(p) (PUT(p, GET(p) & ~0x2))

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

// ==============================================

/* 함수, 변수 선언 */
int mm_init(void);
void mm_free(void *ptr);
void* mm_coalesce(void *ptr);
void* extend_heap(size_t words);
void *find_fit(size_t size);
void place(void *ptr, size_t size);

char* heap_pointer;



/* mm_init - 새로운 힙 메모리를 초기화한다. */
int mm_init(void)
{
    // 힙 포인터 초기화
    if ((heap_pointer = mem_sbrk(4*WSIZE)) == (void *) -1) return -1;

    PUT(heap_pointer, PACK(0, 0)); // 패딩
    PUT(heap_pointer + WSIZE, PACK(DSIZE, 1)); // 프롤로그 헤더
    PUT(heap_pointer + 2*WSIZE, PACK(DSIZE, 1)); // 프롤로그 푸터
    PUT(heap_pointer + 3*WSIZE, PACK(0, 1) | 0x2); // 에필로그 헤더 (PREV_ALLOC=1: 프롤로그 할당됨)

    heap_pointer += 2*WSIZE;  // 프롤로그 푸터 위치를 가리키도록 이동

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
    // alloc 블록 footer 없음 → 오버헤드 WSIZE(헤더만)
    if (size <= DSIZE) asize = 2*DSIZE;
    else asize = DSIZE * ((size + WSIZE + (DSIZE -1)) / DSIZE);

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

/* size가 들어갈 수 있는 블록을 찾는다. 일단은 first fit 방식으로 구현 */
void *find_fit(size_t size){
    char* ptr = heap_pointer;
    // 처음부터 에필로그까지 탐색
    while(GET_SIZE(HEADER_PTR(ptr)) != 0){
        if(GET_ALLOC(HEADER_PTR(ptr)) == 0 && GET_SIZE(HEADER_PTR(ptr)) >= size){
            return ptr; // 적합한 블록 찾으면 반환
        }
        ptr = NEXT_BLOCK_PTR(ptr); // 다음 블록으로 이동
    }
    return NULL; // 적합한 블록 없음
}

/* ptr에 size만큼 할당 */
void place(void *ptr, size_t size){
    size_t cur_size = GET_SIZE(HEADER_PTR(ptr));
    size_t rest_size = cur_size - size;
    unsigned int prev_alloc_bit = GET_PREV_ALLOC(HEADER_PTR(ptr));

    if (rest_size >= 2 * DSIZE) {
        // 앞부분: 할당 블록 (footer 없음, PREV_ALLOC 보존)
        PUT(HEADER_PTR(ptr), PACK(size, 1) | prev_alloc_bit);
        // 뒷부분: free 블록 (header + footer, PREV_ALLOC=1)
        void *next = NEXT_BLOCK_PTR(ptr);
        PUT(HEADER_PTR(next), PACK(rest_size, 0) | 0x2);
        PUT(FOOTER_PTR(next), PACK(rest_size, 0));
    } else {
        // 통째로 할당 (footer 없음), 다음 블록에 PREV_ALLOC=1 표시
        PUT(HEADER_PTR(ptr), PACK(cur_size, 1) | prev_alloc_bit);
        SET_PREV_ALLOC(HEADER_PTR(NEXT_BLOCK_PTR(ptr)));
    }
}

/* mm_free - 블럭의 할당 비트를 0으로 만들고, 양 옆 블록과 연결을 시도한다. */
void mm_free(void *ptr)
{
    char* header = HEADER_PTR(ptr);
    size_t size = GET_SIZE(header);
    unsigned int prev_alloc_bit = GET_PREV_ALLOC(header);

    // free 블록은 header + footer 모두 작성
    PUT(header, PACK(size, 0) | prev_alloc_bit);
    PUT(FOOTER_PTR(ptr), PACK(size, 0));
    // 다음 블록의 PREV_ALLOC 비트 클리어
    CLEAR_PREV_ALLOC(HEADER_PTR(NEXT_BLOCK_PTR(ptr)));

    mm_coalesce(ptr);
}

/* ptr 주소의 양 옆 메모리를 보고, 연결을 시도한다. */
void* mm_coalesce(void *ptr){
    // 이전 블록 할당 여부: 헤더의 PREV_ALLOC 비트 사용 (alloc 블록 footer 없으므로)
    unsigned int prev_alloc = GET_PREV_ALLOC(HEADER_PTR(ptr));
    char* next_head = HEADER_PTR(NEXT_BLOCK_PTR(ptr));
    unsigned int next_alloc = GET_ALLOC(next_head);
    size_t size = GET_SIZE(HEADER_PTR(ptr));
    unsigned int cur_prev_alloc = GET_PREV_ALLOC(HEADER_PTR(ptr));

    // Case 1: 양 옆 할당
    if (prev_alloc && next_alloc) return ptr;

    // Case 2: 이전 할당, 다음 free
    if (prev_alloc && !next_alloc){
        size += GET_SIZE(next_head);
        PUT(HEADER_PTR(ptr), PACK(size, 0) | cur_prev_alloc);
        PUT(FOOTER_PTR(ptr), PACK(size, 0));
        return ptr;
    }

    // Case 3: 이전 free, 다음 할당 (이전이 free이므로 footer 존재 → PREV_BLOCK_PTR 안전)
    if (!prev_alloc && next_alloc){
        void *prev_bp = PREV_BLOCK_PTR(ptr);
        unsigned int prev_prev_alloc = GET_PREV_ALLOC(HEADER_PTR(prev_bp));
        size += GET_SIZE(HEADER_PTR(prev_bp));
        PUT(HEADER_PTR(prev_bp), PACK(size, 0) | prev_prev_alloc);
        PUT(FOOTER_PTR(ptr), PACK(size, 0));
        return prev_bp;
    }

    // Case 4: 양 옆 둘 다 free
    {
        void *prev_bp = PREV_BLOCK_PTR(ptr);
        unsigned int prev_prev_alloc = GET_PREV_ALLOC(HEADER_PTR(prev_bp));
        size += GET_SIZE(HEADER_PTR(prev_bp)) + GET_SIZE(next_head);
        PUT(HEADER_PTR(prev_bp), PACK(size, 0) | prev_prev_alloc);
        PUT(FOOTER_PTR(prev_bp), PACK(size, 0));
        return prev_bp;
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

    // 새 free 블록 헤더/푸터 설정 (기존 에필로그 덮어쓰기, PREV_ALLOC 비트 보존)
    unsigned int prev_alloc_bit = GET_PREV_ALLOC(ptr - WSIZE);
    PUT(ptr - WSIZE, PACK(size, 0) | prev_alloc_bit);
    PUT(ptr - WSIZE + size - WSIZE, PACK(size, 0));

    // 새 에필로그 헤더 (앞에 free 블록이 오므로 PREV_ALLOC=0)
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

    // 요청 size 정렬
    size_t asize;
    if (size <= DSIZE) asize = 2 * DSIZE;
    else asize = DSIZE * ((size + WSIZE + (DSIZE - 1)) / DSIZE);

    // 현재 블록의 크기
    size_t cur_size = GET_SIZE(HEADER_PTR(ptr));
    // 축소 요청이면 그냥 반환
    if (cur_size >= asize) return ptr;

    // 다음 블록 정보
    size_t next_size = GET_SIZE(HEADER_PTR(NEXT_BLOCK_PTR(ptr)));
    int next_alloc = GET_ALLOC(HEADER_PTR(NEXT_BLOCK_PTR(ptr)));

    // CASE 1: 다음 블록이 free이고 합쳐서 충분한 크기일 때
    if (next_alloc == 0 && cur_size + next_size >= asize) {
        // 기존 블록 free
        PUT(HEADER_PTR(ptr), PACK(cur_size + next_size, 0));
        PUT(FOOTER_PTR(ptr), PACK(cur_size + next_size, 0));
        place(ptr, cur_size + next_size);
        return ptr;
    }

    // CASE 2: 다음 블록이 에필로그라 힙을 확장해야할 때
    if (next_size == 0) {
        size_t extend_size = asize - cur_size;
        
        size_t max_size = MAX(extend_size, CHUNKSIZE);
        if (extend_heap(max_size / WSIZE) == NULL) return NULL;

        next_size = GET_SIZE(HEADER_PTR(NEXT_BLOCK_PTR(ptr)));

        PUT(HEADER_PTR(ptr), PACK(cur_size + next_size, 0));
        PUT(FOOTER_PTR(ptr), PACK(cur_size + next_size, 0));
        place(ptr, cur_size + next_size);
        return ptr;
    }

    // CASE 3: 나머지 경우 — 새 위치에 malloc 후 복사
    {
        void *newptr = mm_malloc(size);
        if (newptr == NULL) return NULL;
        memcpy(newptr, ptr, cur_size - WSIZE); // alloc 블록 footer 없으므로 WSIZE 빼기
        mm_free(ptr);
        return newptr;
    }

}
