#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "Matrix44.h"

using namespace vxCore;

const Matrix44 Matrix44::identity44{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0,
									0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};

Matrix44::Matrix44() {}

Matrix44::Matrix44(const Matrix44 &src)
{
	memcpy(m_matrix, src.m_matrix, 16 * sizeof(scalar));
}

Matrix44::Matrix44(const scalar m[])
{
	memcpy(m_matrix, m, 16 * sizeof(scalar));
}

Matrix44::Matrix44(std::initializer_list<scalar> list)
{
	auto i = 0;
	for (auto &&d : list)
	{
		m_matrix[i] = d;
		++i;
	}
}

Matrix44::~Matrix44()
{
	// array will be destructed by itself
}

Status::code Matrix44::get(scalar dest[]) const
{
	memcpy(dest, m_matrix, 16 * sizeof(scalar));
	return Status::code::kSuccess;
}

Matrix44 Matrix44::transpose() const
{
	Matrix44 t;
	for (unsigned int r = 0; r < 4; ++r)
	{
		for (unsigned int c = 0; c < 4; ++c)
		{
			t(c, r) = (*this)(r, c);
		}
	}
	return t;
}

Matrix44 &Matrix44::setToIdentity()
{
	m_matrix[0] = 1.0;
	m_matrix[1] = 0.0;
	m_matrix[2] = 0.0;
	m_matrix[3] = 0.0;

	m_matrix[4] = 0.0;
	m_matrix[5] = 1.0;
	m_matrix[6] = 0.0;
	m_matrix[7] = 0.0;

	m_matrix[8] = 0.0;
	m_matrix[9] = 0.0;
	m_matrix[10] = 1.0;
	m_matrix[11] = 0.0;

	m_matrix[12] = 0.0;
	m_matrix[13] = 0.0;
	m_matrix[14] = 0.0;
	m_matrix[15] = 1.0;

	return *this;
}

Matrix44 &Matrix44::setToProduct(const Matrix44 &a, const Matrix44 &b)
{
	*this = a * b;
	return *this;
}

Matrix44 &Matrix44::operator+=(const Matrix44 &right)
{
	for (int i = 0; i < 16; ++i)
	{
		m_matrix[i] += right.m_matrix[i];
	}
	return *this;
}

Matrix44 Matrix44::operator+(const Matrix44 &right) const
{
	Matrix44 out(*this);
	out += right;
	return out;
}

Matrix44 &Matrix44::operator-=(const Matrix44 &right)
{
	for (int i = 0; i < 16; ++i)
	{
		m_matrix[i] -= right.m_matrix[i];
	}
	return *this;
}

Matrix44 Matrix44::operator-(const Matrix44 &right) const
{
	Matrix44 out(*this);
	out -= right;
	return out;
}

Matrix44 &Matrix44::operator*=(const Matrix44 &right)
{
	*this = *this * right;
	return *this;
}

Matrix44 Matrix44::operator*(const Matrix44 &right) const
{
	Matrix44 m;
	for (unsigned int i = 0; i < 4; ++i)
	{
		for (unsigned int j = 0; j < 4; ++j)
		{
			m(i, j) = (*this)(i, 0) * right(0, j) + (*this)(i, 1) * right(1, j) +
					  (*this)(i, 2) * right(2, j) + (*this)(i, 3) * right(3, j);
		}
	}
	return m;
}

Matrix44 &Matrix44::operator*=(scalar s)
{
	for (int i = 0; i < 16; ++i)
	{
		m_matrix[i] *= s;
	}
	return *this;
}

Matrix44 Matrix44::operator*(scalar s) const
{
	Matrix44 out(*this);
	out *= s;
	return out;
}

const scalar *Matrix44::operator[](unsigned int row) const
{
	return &m_matrix[row * 4];
}

bool Matrix44::operator==(const Matrix44 &other) const
{
	auto r = memcmp(m_matrix, other.m_matrix, 16 * sizeof(scalar));
	return r == 0;
}

bool Matrix44::operator!=(const Matrix44 &other) const
{
	auto r = memcmp(m_matrix, other.m_matrix, 16 * sizeof(scalar));
	return r != 0;
}

Matrix44 &Matrix44::operator=(const Matrix44 &other)
{
	memcpy(m_matrix, other.m_matrix, 16 * sizeof(scalar));
	return *this;
}

Matrix44 Matrix44::inverse() const
{
	scalar a[4][8];
	for (unsigned int r = 0; r < 4; ++r)
	{
		for (unsigned int c = 0; c < 4; ++c)
		{
			a[r][c] = (*this)(r, c);
			a[r][c + 4] = (r == c) ? scalar(1.0) : scalar(0.0);
		}
	}

	for (unsigned int col = 0; col < 4; ++col)
	{
		unsigned int pivot = col;
		scalar best = std::fabs(a[col][col]);
		for (unsigned int r = col + 1; r < 4; ++r)
		{
			const scalar v = std::fabs(a[r][col]);
			if (v > best)
			{
				best = v;
				pivot = r;
			}
		}
		if (best < scalar(1e-18))
		{
			return identity44;
		}
		if (pivot != col)
		{
			for (unsigned int c = 0; c < 8; ++c)
			{
				std::swap(a[col][c], a[pivot][c]);
			}
		}
		const scalar diag = a[col][col];
		for (unsigned int c = 0; c < 8; ++c)
		{
			a[col][c] /= diag;
		}
		for (unsigned int r = 0; r < 4; ++r)
		{
			if (r == col)
			{
				continue;
			}
			const scalar f = a[r][col];
			if (f == scalar(0.0))
			{
				continue;
			}
			for (unsigned int c = 0; c < 8; ++c)
			{
				a[r][c] -= f * a[col][c];
			}
		}
	}

	Matrix44 inv;
	for (unsigned int r = 0; r < 4; ++r)
	{
		for (unsigned int c = 0; c < 4; ++c)
		{
			inv(r, c) = a[r][c + 4];
		}
	}
	return inv;
}

Matrix44 Matrix44::adjoint() const { return inverse().transpose() * det4x4(); }

Matrix44 Matrix44::homogenize() const
{
	Matrix44 h(*this);
	const scalar w = h(3, 3);
	if (std::fabs(w) > scalar(1e-18))
	{
		h *= (scalar(1.0) / w);
	}
	return h;
}

scalar Matrix44::det4x4() const
{
	const scalar m00 = (*this)(0, 0);
	const scalar m01 = (*this)(0, 1);
	const scalar m02 = (*this)(0, 2);
	const scalar m03 = (*this)(0, 3);
	const scalar m10 = (*this)(1, 0);
	const scalar m11 = (*this)(1, 1);
	const scalar m12 = (*this)(1, 2);
	const scalar m13 = (*this)(1, 3);
	const scalar m20 = (*this)(2, 0);
	const scalar m21 = (*this)(2, 1);
	const scalar m22 = (*this)(2, 2);
	const scalar m23 = (*this)(2, 3);
	const scalar m30 = (*this)(3, 0);
	const scalar m31 = (*this)(3, 1);
	const scalar m32 = (*this)(3, 2);
	const scalar m33 = (*this)(3, 3);

	const scalar c0 = m22 * m33 - m23 * m32;
	const scalar c1 = m21 * m33 - m23 * m31;
	const scalar c2 = m21 * m32 - m22 * m31;
	const scalar c3 = m20 * m33 - m23 * m30;
	const scalar c4 = m20 * m32 - m22 * m30;
	const scalar c5 = m20 * m31 - m21 * m30;

	return m00 * (m11 * c0 - m12 * c1 + m13 * c2) -
		   m01 * (m10 * c0 - m12 * c3 + m13 * c4) +
		   m02 * (m10 * c1 - m11 * c3 + m13 * c5) -
		   m03 * (m10 * c2 - m11 * c4 + m12 * c5);
}

scalar Matrix44::det3x3() const
{
	const scalar a = (*this)(0, 0);
	const scalar b = (*this)(0, 1);
	const scalar c = (*this)(0, 2);
	const scalar d = (*this)(1, 0);
	const scalar e = (*this)(1, 1);
	const scalar f = (*this)(1, 2);
	const scalar g = (*this)(2, 0);
	const scalar h = (*this)(2, 1);
	const scalar i = (*this)(2, 2);
	return a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
}

bool Matrix44::isEquivalent(const Matrix44 &other, scalar eps) const
{
	for (int i = 0; i < 16; ++i)
	{
		if (std::fabs(m_matrix[i] - other.m_matrix[i]) > eps)
		{
			return false;
		}
	}
	return true;
}

bool Matrix44::isSingular() const { return std::fabs(det4x4()) < scalar(1e-18); }

void Matrix44::setOrigin(const v3s &orig) const
{
	m_matrix[12] = orig.x();
	m_matrix[13] = orig.y();
	m_matrix[14] = orig.z();
}

v3s Matrix44::origin() const
{
	return v3s(m_matrix[12], m_matrix[13], m_matrix[14]);
}

v3s Matrix44::getScale() const
{
	return v3s(m_matrix[0], m_matrix[5], m_matrix[10]);
}

v3s Matrix44::transformPoint(const v3s &p) const
{
	const scalar x = p.x();
	const scalar y = p.y();
	const scalar z = p.z();
	return v3s(x * m_matrix[0] + y * m_matrix[4] + z * m_matrix[8] + m_matrix[12],
			   x * m_matrix[1] + y * m_matrix[5] + z * m_matrix[9] + m_matrix[13],
			   x * m_matrix[2] + y * m_matrix[6] + z * m_matrix[10] + m_matrix[14]);
}

v3s Matrix44::transformVector(const v3s &v) const
{
	const scalar x = v.x();
	const scalar y = v.y();
	const scalar z = v.z();
	return v3s(x * m_matrix[0] + y * m_matrix[4] + z * m_matrix[8],
			   x * m_matrix[1] + y * m_matrix[5] + z * m_matrix[9],
			   x * m_matrix[2] + y * m_matrix[6] + z * m_matrix[10]);
}

v3s Matrix44::transformNormal(const v3s &n) const
{
	const Matrix44 inv = inverse();
	const v3s out(inv(0, 0) * n.x() + inv(0, 1) * n.y() + inv(0, 2) * n.z(),
				  inv(1, 0) * n.x() + inv(1, 1) * n.y() + inv(1, 2) * n.z(),
				  inv(2, 0) * n.x() + inv(2, 1) * n.y() + inv(2, 2) * n.z());
	const scalar len = out.length();
	if (len < scalar(1e-18))
	{
		return n;
	}
	return out / len;
}

scalar &Matrix44::operator()(unsigned int row, unsigned int col)
{
	return (m_matrix[4 * row + col]);
}

scalar Matrix44::operator()(unsigned int row, unsigned int col) const
{
	return (m_matrix[4 * row + col]);
}

scalar *Matrix44::operator[](unsigned int row) { return &m_matrix[4 * row]; }
