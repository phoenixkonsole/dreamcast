// Dreamcast port: the few pieces of Boost that The Dark Mod uses, made from the C++11 library.
#pragma once
#include <memory>
#include <functional>
namespace boost {
using std::shared_ptr;
using std::weak_ptr;
using std::enable_shared_from_this;
using std::dynamic_pointer_cast;
using std::static_pointer_cast;
using std::function;
using std::bind;
struct noncopyable {
	noncopyable() {}
	noncopyable( const noncopyable & ) = delete;
	noncopyable &operator=( const noncopyable & ) = delete;
};
}
