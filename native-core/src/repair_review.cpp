// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/repair_review.hpp"
#include "syspulse/native/gui_utf8.hpp"
#include <algorithm>
#include <condition_variable>
#include <istream>
#include <mutex>
#include <ostream>
#include <streambuf>
#include <utility>
namespace syspulse::native {
struct RepairReviewSession::State {
    explicit State(std::size_t limit,std::chrono::milliseconds duration):cap(limit),timeout(duration){}
    mutable std::mutex mutex;
    std::condition_variable cv;
    const std::size_t cap;
    const std::chrono::milliseconds timeout;
    RepairReviewSnapshot view;
    std::string answer;
    std::chrono::steady_clock::time_point deadline;
    bool append(const char* p,std::size_t n){
        std::lock_guard<std::mutex> lock(mutex);
        if(view.overflow)return false;
        if(n>cap-view.transcript.size()){
            view.overflow=true;view.cancelled=true;view.waiting=false;answer.clear();cv.notify_all();return false;
        }
        // Do not pass untrusted control bytes through a visual review.
        if(std::any_of(p,p+n,[](unsigned char c){return (c<32&&c!='\n'&&c!='\t')||c==127;})){
            view.overflow=true;view.cancelled=true;view.waiting=false;answer.clear();cv.notify_all();return false;
        }
        view.transcript.append(p,n);return true;
    }
    struct Output:std::streambuf {
        State& s;explicit Output(State& state):s(state){}
        std::streamsize xsputn(const char* p,std::streamsize n)override{return n>=0&&s.append(p,static_cast<std::size_t>(n))?n:0;}
        int_type overflow(int_type c)override{if(traits_type::eq_int_type(c,traits_type::eof()))return traits_type::not_eof(c);const char ch=traits_type::to_char_type(c);return s.append(&ch,1)?c:traits_type::eof();}
    };
    struct Input:std::streambuf {
        State& s;std::string line;explicit Input(State& state):s(state){}
        int_type underflow()override{
            std::unique_lock<std::mutex> lock(s.mutex);
            if(s.view.cancelled||s.view.overflow)return traits_type::eof();
            // Complete output is checked at the decision boundary, including
            // UTF-8 split across stream writes. No invisible/directional text.
            auto text=std::string_view(s.view.transcript);
            while(!text.empty()){
                if(text.front()=='\n'){text.remove_prefix(1);continue;}
                auto scalar=utf8Scalar(text);
                if(!scalar.bytes||!visibleScalar(scalar.value)){
                    s.view.overflow=true;s.view.cancelled=true;return traits_type::eof();
                }
                text.remove_prefix(scalar.bytes);
            }
            // Called only when all previously authorized bytes were consumed.
            s.answer.clear();++s.view.request;s.view.waiting=true;
            s.deadline=std::chrono::steady_clock::now()+s.timeout;
            if(!s.cv.wait_until(lock,s.deadline,[&]{return s.view.cancelled||!s.view.waiting;})){
                s.view.cancelled=true;s.view.waiting=false;s.answer.clear();return traits_type::eof();
            }
            if(s.view.cancelled)return traits_type::eof();
            line=std::move(s.answer);s.answer.clear();
            if(line.empty())return traits_type::eof();
            setg(line.data(),line.data(),line.data()+line.size());return traits_type::to_int_type(*gptr());
        }
    };
};
RepairReviewSession::RepairReviewSession(std::size_t cap,std::chrono::milliseconds timeout):state_(std::make_shared<State>(std::clamp<std::size_t>(cap,1,65536),std::clamp(timeout,std::chrono::milliseconds(1),std::chrono::milliseconds(180000)))){}
RepairReviewSession::~RepairReviewSession(){cancel();if(worker_.joinable())worker_.join();}
bool RepairReviewSession::start(Worker fn){
    std::lock_guard<std::mutex> lifecycle(lifecycle_);
    if(!fn||active())return false;
    if(worker_.joinable())worker_.join();
    {std::lock_guard<std::mutex> lock(state_->mutex);const auto last=state_->view.request;state_->view={};state_->view.request=last;state_->view.running=true;state_->answer.clear();}
    try{worker_=std::thread([s=state_,fn=std::move(fn)]{
        State::Input ib(*s);State::Output ob(*s);std::istream in(&ib);std::ostream out(&ob);int result=1;
        try{result=fn(in,out);}catch(...){out<<"\nRepair worker failed; inspect recovery state before another attempt.\n";}
        std::lock_guard<std::mutex> lock(s->mutex);s->view.waiting=false;s->view.running=false;s->view.result=result;s->answer.clear();s->cv.notify_all();
    });}catch(...){std::lock_guard<std::mutex> lock(state_->mutex);state_->view.running=false;state_->view.result=1;return false;}
    return true;
}
RepairReviewSnapshot RepairReviewSession::snapshot()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->view;}
bool RepairReviewSession::active()const{std::lock_guard<std::mutex> lock(state_->mutex);return state_->view.running;}
bool RepairReviewSession::submit(std::uint64_t request,const std::string& answer){
    if(answer.size()>64||!std::all_of(answer.begin(),answer.end(),[](unsigned char c){return c>=32&&c<=126;}))return false;
    std::lock_guard<std::mutex> lock(state_->mutex);auto& v=state_->view;
    if(!v.running||!v.waiting||v.cancelled||v.overflow||v.request!=request)return false;
    if(std::chrono::steady_clock::now()>=state_->deadline){v.cancelled=true;v.waiting=false;state_->cv.notify_all();return false;}
    state_->answer=answer+'\n';v.waiting=false;state_->cv.notify_all();return true;
}
void RepairReviewSession::cancel() noexcept{std::lock_guard<std::mutex> lock(state_->mutex);if(!state_->view.running)return;state_->view.cancelled=true;state_->view.waiting=false;state_->answer.clear();state_->cv.notify_all();}
}
